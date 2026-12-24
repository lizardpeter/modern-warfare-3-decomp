"""ODE 0.5: the game's copy of the physics solver against upstream's source, single precision, on the game's structures
(external/config/ode/game_layout.h).

First the functions that only do arithmetic, on random vectors, quaternions and masses. Then small scenes, built and stepped
with the exe's own functions: boxes that fall on the ground, a chain of jointed bodies as a ragdoll is, and two bodies in
contact. Every ODE function the exe enters on the way is run against the source from that very state. The game changed the
solver's core (rows of its own layout, another random order) and replaced the joints' function tables, so those functions
have no counterpart to compare with: they only drive the scenes.
"""
import math
import random
import struct

import build
from model import ROOT, read_tsv
from replay import ARGS, X, Replay

LIBRARIES = ("ode",)
# the exe's function: the one it is in the source
RENAMED = {"dFactorCholesky3": "dFactorCholesky", "dSolveCholesky3": "dSolveCholesky", "dInvertPDMatrix3": "dInvertPDMatrix",
           "ContactGetInfo2": "contactGetInfo2", "ODE_CollideBoxBox": "dBoxBox"}
RCX, RDX, R8, R9 = ARGS

WORLD, BODY, GEOM, CONTACT_JOINT, JOINT = 0x14D70, 0x170, 0x100, 0xD0, 0x160   # a world has the solver's rows at its end
POS, QUATERNION, ROTATION, FORCES = 0x100, 0x110, 0x120, 0xB8
BALL, HINGE, SLIDER, CONTACT, ORIENTATION, PATH, UNIVERSAL, FIXED, NULL, AMOTOR = range(1, 11)
TYPE, FLAGS, SPACE_CLASS = 8, 12, 2
SURFACE = struct.Struct("<i10f")
CONTACT_GEOM = 0x20   # three floats of position and normal, depth, surface flags


def size_three(register):
    """The game's matrix functions are upstream's with n = 3 built in."""
    return lambda m: m.mu.reg_write(register, 3)


def no_step_info(m):
    """The game's GetInfo2 functions take (joint, step info, info), upstream's (joint, info)."""
    m.mu.reg_write(RDX, m.mu.reg_read(R8))


LO, HI = 0x40, 0x48   # in dxJoint::Info2


class Limits:
    """The game's rows hold their own limits: its Info2 has lo and hi a whole row apart and next to each other, upstream's one
    float apart in arrays of their own. The source's function gets such arrays, and what it writes there is compared with
    what the game's wrote in the rows."""

    def __init__(self, m, prepare=None):
        self.prepare, self.arrays = prepare, [m.alloc(32), m.alloc(32)]

    def before(self, m):
        info = m.mu.reg_read(R8)
        for field, array in zip((LO, HI), self.arrays):
            m.u64(info + field, array)
        if self.prepare:
            self.prepare(m)

    def moved(self, m):
        info = m.mu.reg_read(R8)
        row = 4 * m.r32(info + 0x28)
        return {array + 4 * k + b: m.r64(info + field) + row * k + b
                for field, array in zip((LO, HI), self.arrays) for k in range(6) for b in range(4)}


def whole_sides(m):
    """The game's dBoxBox takes half the sides, upstream's halves them itself."""
    sp = m.mu.reg_read(X.UC_X86_REG_RSP)
    second = m.r64(sp + 0x30)
    for register, side in ((R8, m.mu.reg_read(R8)), (None, second)):
        p = m.alloc(16)
        m.floats(p, [2 * m.f32(side + 4 * k) for k in range(3)])
        if register is None:
            m.u64(sp + 0x30, p)
        else:
            m.mu.reg_write(register, p)


def run(exe, build_id, functions, address):
    library = build.build(*LIBRARIES)
    m = Replay(exe, library, functions)
    game = {r["name"]: int(r["va"], 16) for r in read_tsv(ROOT / "records" / "names.tsv")  # what the game added to ODE's files
            if r["build"] == build_id and r["source"].startswith(("physics/", "universal/pool"))}
    at = lambda name: address[name][0] if name in address else game[name]  # noqa: E731
    call = lambda name, *a: m.call(at(name), *a)  # noqa: E731
    m.before = {at(n): f for n, f in (("dFactorCholesky3", size_three(RDX)), ("dSolveCholesky3", size_three(R8)),
                                      ("dInvertPDMatrix3", size_three(R8)))}
    m.before |= {at(n): no_step_info for n in ("fixedGetInfo2",)}
    m.before[at("ODE_CollideBoxBox")] = whole_sides
    for name, prepare in (("dxJointLimitMotor::addLimot", None), ("hingeGetInfo2", no_step_info), ("sliderGetInfo2", no_step_info),
                          ("ContactGetInfo2", no_step_info)):
        limits = Limits(m, prepare)
        m.before[at(name)], m.moved[at(name)] = limits.before, limits.moved
    # the angles are the joint's own in upstream, the caller's array in the game
    angles = library[3]["?angle@dxJointAMotor@@2PAMA"]
    m.moved[at("amotorComputeEulerAngles")] = lambda m: {angles + i: m.mu.reg_read(R8) + i for i in range(12)}
    # the game writes one more field in each row, whether it is one-sided (Info2 +0x50); see the end
    contact = at("ContactGetInfo2")
    m.padding[contact] = lambda m: [m.r64(m.mu.reg_read(R8) + 0x50) + 4 * k * m.r32(m.mu.reg_read(R8) + 0x28) + b
                                    for k in range(3) for b in range(4)]
    m.first = 200    # the scenes reach a function's rarer cases late
    for c in ("dxGeom", "dxUserGeom", "dxSpace", "dxSimpleSpace", "dxBox", "dxGeomTransform"):
        name = f"{c}::`scalar deleting destructor'"   # the compiler's own, not in the source
        if f"??_G{c}@@UEAAPEAXI@Z" in library[3]:     # the linker merged the two spaces'
            m.back[library[3][f"??_G{c}@@UEAAPEAXI@Z"]] = game.get(name) or game["dxSimpleSpace::`scalar deleting destructor'"]
    rnd = random.Random(11)

    def vector(n=3, size=10.0):
        return [rnd.uniform(-size, size) for _ in range(n)]

    def unit(n=3):
        v = [rnd.gauss(0, 1) for _ in range(n)]
        length = math.sqrt(sum(c * c for c in v))
        return [c / length for c in v]

    def rotation(q):
        w, x, y, z = q
        return [1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 0,
                2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x), 0,
                2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y), 0]

    def floats(*values):
        p = m.alloc(4 * len(values) + 16)
        m.floats(p, values)
        return p

    # -- arithmetic
    out, out2 = m.alloc(64), m.alloc(64)
    special = ([0, 0, 0], [0, 0, 1], [1, 0, 0], [0, -1, 0], [1e-20, 0, 0], [3, 3, 3], [-2, 5, -5])
    for i in range(40):
        v = special[i] if i < len(special) else vector() if i % 2 else unit()
        p = floats(*v, 0)
        call("dNormalize3", p)
        call("dPlaneSpace", floats(*(unit() if i >= len(special) or v == [0, 0, 0] else v)), out, out2)
        p = floats(*(vector(4) if i else (0, 0, 0, 0)))
        call("dNormalize4", p)
        a, b = floats(*unit(4)), floats(*unit(4))
        for k in "0123":
            call(f"dQMultiply{k}", out, a, b)
        call("dRfromQ", out, a)
        call("dDQfromW", out, floats(*vector()), a)
        # rotations by every angle, so that dQfromR takes each of its cases
        q = unit(4) if i % 5 else ([1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1])[i // 5 % 4]
        call("dQfromR", out, floats(*rotation(q)))
        call("dRFrom2Axes", out, *vector())
        call("dRSetIdentity", out)
        call("dSetZero", out, i % 13)
        call("dSetValue", out, i % 13, rnd.uniform(-5, 5))
        call("sinc", rnd.uniform(-1e-4, 1e-4) if i % 2 else rnd.uniform(-7, 7))

        mass = m.alloc(80)
        call("dMassSetZero", mass)
        total = rnd.uniform(0.1, 500)
        sides = [rnd.uniform(0.5, 60) for _ in range(3)]
        call("dMassSetSphereTotal", mass, total, sides[0])
        call("dMassSetCylinderTotal", mass, total, 1 + i % 3, *sides[:2])
        call("dMassSetCappedCylinderTotal", mass, total, 1 + i % 3, *sides[:2])
        call("dMassSetBoxTotal", mass, total, *sides)
        call("dMassAdjust", mass, rnd.uniform(0.1, 500))
        call("dMassSetParameters", mass, total, *vector(3, 1), *[rnd.uniform(5, 9) for _ in range(3)], *vector(3, 1))
        call("dInvertPDMatrix3", mass + 0x14, out)
    call("dInvertPDMatrix3", floats(*[0] * 12), out)      # not positive definite
    for _ in range(20):
        call("dLineClosestApproach", floats(*vector()), floats(*unit()), floats(*vector()), floats(*unit()), out, out2)
        call("dLineClosestApproach", floats(*vector()), floats(1, 0, 0), floats(*vector()), floats(-1, 0, 0), out, out2)
        for n in (1, 2):
            call("cullPoints", n, floats(*vector(4)), n, 0, out)
        n = rnd.randrange(5, 9)
        points = floats(*[c for k in range(n) for c in (3 * math.cos(k * 6.28 / n) + rnd.random(), 2 * math.sin(k * 6.28 / n))])
        call("cullPoints", n, points, 4, rnd.randrange(n), out)

    # -- scenes
    # geometries come from the game's pool, which it finds them in again when a body goes: Phys_GeomFree starts with
    # cmp dword [rdx+5C], 3 and lea r8, [pool]
    free = at("Phys_GeomFree")
    pool = free + 11 + struct.unpack("<i", m.read(free + 7, 4))[0]
    call("Pool_Init", pool, m.alloc(2 * 65), m.alloc(GEOM * 64), GEOM, 64)

    def body(world, position, q, sides, mass):
        b, inertia = m.alloc(BODY), m.alloc(80)
        call("ODE_BodyInit", b, world)
        call("dMassSetBoxTotal", inertia, mass, *sides)
        call("dBodySetMass", b, inertia)
        call("dBodyGetMass", b, inertia)
        call("dBodySetPosition", b, *position)
        call("dBodySetQuaternionExact", b, floats(*q))
        call("dBodySetRotation", b, floats(*rotation(q)))
        call("dBodySetLinearVel", b, *vector(3, 20))
        call("dBodySetAngularVel", b, *vector(3, 3))
        call("dBodySetData", b, out)
        for getter in ("Position", "Rotation", "Quaternion", "LinearVel", "AngularVel", "Data"):
            call(f"dBodyGet{getter}", b)
        g = call("Pool_Alloc", pool)
        call("ODE_BoxInit", g, 0, b, *sides)
        call("dGeomBoxGetLengths", g, out)
        call("dBodySetPosition", b, *position)
        call("dBodySetRotation", b, floats(*rotation(q)))
        call("dBodySetQuaternionExact", b, floats(*q))
        for getter in ("Position", "Rotation", "BodyNext"):
            call(f"dGeomGet{getter}", g)
        return b, g

    def scene(joints, count, steps, dt=0.05, pair=False, plain=()):
        world = m.alloc(WORLD)
        call("ODE_WorldInit", world)
        call("dWorldSetGravity", world, 0.0, 0.0, -800.0)
        call("dWorldSetERP", world, 0.8)
        call("dWorldSetCFM", world, 1e-4)
        call("dWorldSetContactMaxCorrectingVel", world, 20.0)
        call("dWorldSetContactSurfaceLayer", world, 0.001)
        call("dWorldSetQuickStepNumIterations", world, 10)
        call("dWorldSetAutoDisableFlag", world, 1)
        call("dWorldSetAutoDisableSteps", world, 3)
        call("dWorldSetAutoDisableTime", world, 0.2)
        call("dWorldSetAutoDisableLinearThreshold", world, 2.0)
        call("dWorldSetAutoDisableAngularThreshold", world, 0.5)
        call("ODE_WorldSetAngularVelocityMax", world, 100.0)
        bodies = [body(world, [k * 14.0 + rnd.random(), rnd.random(), 12.0 + 3 * k], unit(4), [rnd.uniform(6, 14) for _ in range(3)],
                       rnd.uniform(2, 40)) for k in range(count)]
        made = []
        for k, kind in enumerate(joints):
            j = m.alloc(JOINT)
            call({AMOTOR: "dJointCreateAMotor", BALL: "dJointCreateBall", HINGE: "dJointCreateHinge"}[kind], world, j)
            first, second = bodies[k % (count - 1)][0], bodies[k % (count - 1) + 1][0]
            call("dJointAttach", j, *((first, second) if k % 4 != 3 else (0, first) if kind != AMOTOR else (first, 0)))
            anchor = [k % (count - 1) * 14.0 + 7, 0.0, 13.0 + 3 * (k % (count - 1))]
            if kind == BALL:
                loose = m.alloc(JOINT)
                call("dJointCreateBall", world, loose)       # attached to nothing
                call("dJointSetBallAnchor", loose, *anchor)
                call("dJointDestroy", loose)
                call("dJointSetBallAnchor", j, *anchor)
                call("dJointGetBallAnchor", j, out), call("dJointGetBallAnchor2", j, out)
            elif kind == HINGE:
                call("dJointSetHingeAnchor", j, *anchor)
                call("dJointSetHingeAxis", j, *unit())
                for parameter, value in ((0, -0.4), (1, 0.5 if k < 5 else -0.3), (2, 0.0), (3, 5.0), (4, 0.9), (5, 0.1), (6, 0.001), (7, 0.2), (8, 0.0)):
                    call("dJointSetHingeParam", j, parameter, value)
            else:
                call("dJointSetAMotorNumAxes", j, 5 - k)
                call("dJointSetAMotorNumAxes", j, 3)
                call("dJointSetAMotorMode", j, k & 1)
                call("dJointSetAMotorNumAxes", j, 3)
                axes = unit(), unit()
                for n, axis in ((0, axes[0]), (2, axes[1])) if k & 1 else ((0, axes[0]), (1, axes[1]), (2, unit())):
                    call("dJointSetAMotorAxis", j, n, n % 3, *axis)
                for parameter, value in ((0, -0.3), (1, 0.4), (3, 9.0), (4, 0.9), (0x100, -0.2), (0x101, 0.2), (0x203, 3.0)):
                    call("dJointSetAMotorParam", j, parameter, value)
            made.append(j)
        for k, kind in enumerate(plain):
            # the exe has no function left that makes these; what it still has is their share of the switches over joint types
            j = m.alloc(JOINT)
            call("ODE_InitJoint", world, j, kind)
            a, b = bodies[k % (count - 1)][0], bodies[k % (count - 1) + 1][0]
            q1, q2 = ([m.f32(p + QUATERNION + 4 * i) for i in range(4)] for p in (a, b))
            if kind == SLIDER:
                m.floats(j + 0x70, unit() + [0]), m.floats(j + 0x80, q2 if k & 1 else q1), m.floats(j + 0x90, vector(3, 5) + [0])
                limits = [j + 0xA0]
            elif kind == UNIVERSAL:
                first = unit()
                other = unit()
                m.floats(j + 0x70, vector(3, 5) + [0]), m.floats(j + 0x80, vector(3, 5) + [0])
                m.floats(j + 0x90, first + [0]), m.floats(j + 0xA0, other + [0]), m.floats(j + 0xB0, q1), m.floats(j + 0xC0, q2)
                limits = [j + 0xD0, j + 0xFC]
            else:
                if kind == FIXED:
                    m.floats(j + 0x70, q1), m.floats(j + 0x80, vector(3, 5) + [0])
                limits = []
            for limit in limits:   # vel, fmax, lostop, histop, fudge, cfm, stop erp, stop cfm, bounce
                low = rnd.uniform(-2, 0.5) * (20 if kind == SLIDER else 1)
                if k == 0:         # past its upper limit, with a motor that stands still
                    m.floats(limit, [0.0, 50.0, -60.0, -50.0, 0.8, 1e-3, 0.4, 1e-4, 0.0])
                    continue
                m.floats(limit, [rnd.choice((0.0, 2.0, -2.0)), rnd.choice((0.0, 50.0)), low, low + rnd.choice((0.0, 0.7)), 0.8, 1e-3, 0.4,
                                 1e-4, rnd.choice((0.0, 0.5))])
            call("dJointAttach", j, *((a, 0) if k % 3 == 2 else (a, b)))
            made.append(j)
        group = m.alloc(16)
        contacts, found = m.alloc(CONTACT_JOINT * 128), m.alloc(CONTACT_GEOM * 32)
        call("ODE_ContactJointGroupInit", group)
        m.u32(group + 4, 128), m.u64(group + 8, contacts)
        still = body(world, [0, 0, -50.0], [1, 0, 0, 0], [2000.0, 2000.0, 100.0], 1000.0)
        ground = still[1]
        call("dBodyDisable", still[0])
        for step in range(steps):
            call("dJointGroupEmpty", group)
            for a, (b, g) in enumerate(bodies):
                for other, body2 in [(ground, 0)] + ([(bodies[1][1], bodies[1][0])] if pair and a == 0 else []):
                    n = call("dCollideBoxBox", g, other, 4, found, CONTACT_GEOM) & 0xFFFFFFFF
                    for c in range(n):
                        surface = m.alloc(SURFACE.size)
                        mode = (0x301C, 0x3014, 0x3018, 0x301D, 0x4)[(step + c) % 5]
                        m.write(surface, SURFACE.pack(mode, rnd.uniform(0, 1.5), 0.4, 0.3, 0.1, 0.8, 1e-4, 0, 0, 0, 0))
                        j = call("dJointCreateContact", world, group, surface, found + c * CONTACT_GEOM)
                        call("dJointAttach", j, *((b, body2) if (c + step) % 3 or body2 else (0, b)))
                if step % 3 == 0:
                    call("dBodyAddForceAtPos", b, *vector(3, 200), *vector())
                    call("dBodyAddRelForce", b, *vector(3, 200))
                    call("dBodyAddRelTorque", b, *vector(3, 200))
                    call("dBodyGetPointVel", b, *vector(), out)
                    call("dBodyGetRelPointVel", b, *vector(), out)
                m.floats(b + 0xD8, unit() if step & 2 else [0, 0, 0])
                call("dBodySetFiniteRotationMode", b, step & 1)
            call("dAreConnectedExcluding", bodies[0][0], bodies[-1][0], CONTACT)
            call("dWorldQuickStep", world, dt)
            for b, g in bodies:
                m.write(b + FORCES, bytes(32))       # upstream's step does this itself, the game after it (Phys_RunServerFrame)
                call("dGeomMoved", g)
                call("dBodyIsEnabled", b)
                if step == steps // 2:
                    call("dBodySetAutoDisableFlag", b, 1)
                    call("dBodySetAutoDisableLinearThreshold", b, 3.0)
                    call("dBodySetAutoDisableAngularThreshold", b, 3.0)
                    call("dBodySetAutoDisableTime", b, 0.1)
                    call("dBodyEnable", b)
            if step % 5 == 4:
                for j, kind in zip(made, joints):
                    for parameter in range(9) if kind in (HINGE, AMOTOR) else ():
                        if kind == HINGE:
                            call("dJointSetHingeParam", j, parameter, rnd.uniform(-1.5, 1.5))
                        else:
                            call("dJointSetAMotorParam", j, parameter + 0x100 * rnd.randrange(4), rnd.uniform(-1.5, 1.5))
        state = [m.read(b + POS, 0x70) for b, _ in bodies]
        assert all(math.isfinite(v) for s in state for v in struct.unpack("<28f", s))
        for j in made:
            call("dJointDestroy", j)
        for b, _ in bodies[:-1]:
            call("dBodyDestroy", b)

    scene([], 3, 24)
    scene([], 2, 24, pair=True)
    scene([BALL, HINGE, AMOTOR, AMOTOR, BALL, HINGE, AMOTOR, HINGE, BALL, AMOTOR, BALL, BALL], 5, 40)
    scene([], 3, 30, pair=True, plain=[SLIDER, UNIVERSAL, FIXED, FIXED, SLIDER, UNIVERSAL, UNIVERSAL, NULL, SLIDER])
    scene([], 4, 20, plain=[SLIDER, UNIVERSAL, UNIVERSAL, SLIDER, FIXED, SLIDER, UNIVERSAL, SLIDER, UNIVERSAL])

    # -- geometry: spaces, transforms and user classes, with no bodies stepped. The table of colliders is the exe's
    dll = library[3]
    m.shared += [(dll[n], size, game[n]) for n, size in (("colliders", 81 * 16), ("user_classes", 160), ("num_user_classes", 4),
                                                         ("colliders_initialized", 4))]
    code = lambda text: m.alloc(len(text) // 2, bytes.fromhex(text))  # noqa: E731
    nothing = code("31C0 C3".replace(" ", ""))                        # xor eax, eax; ret
    box_of = code("0F104150 0F1102 F30F7E4160 660FD64210 C3".replace(" ", ""))   # an AABB getter: copies the one it has
    klass = m.alloc(40, struct.pack("<i4xQQQQ", 32, nothing, box_of, nothing, 0))
    for _ in range(3):
        call("dCreateGeomClass", klass)
        m.u64(klass + 24, 0)      # the next ones have no AABB test of their own
    world = m.alloc(WORLD)
    call("ODE_WorldInit", world)

    def box(space, body_, position, sides):
        g = call("Pool_Alloc", pool)
        call("ODE_BoxInit", g, space, body_, *sides)
        if not body_:
            place = m.alloc(64)
            m.floats(place, position + [0] + rotation(unit(4)))
            m.u64(g + 0x28, place), m.u64(g + 0x30, place + 16)
        call("dGeomMoved", g)
        return g

    contacts = m.alloc(CONTACT_GEOM * 64)
    for turn in range(6):
        call("Pool_Init", pool, m.alloc(2 * 65), m.alloc(GEOM * 64), GEOM, 64)
        spaces = [m.alloc(0xA0) for _ in range(2)]
        for space in spaces:
            call("ODE_InitSimpleSpace", space)
        geoms = []
        for k in range(5 + turn):       # 0 and 2 have no body and overlap: the game takes that for the same body
            b = body(world, vector(3, 12), unit(4), [4, 4, 4], 5.0)[0] if k not in (0, 2) else 0
            geoms.append(box(spaces[k % 2], b, [1.0 + k, 2.0, 3.0] if not b else vector(3, 12), [rnd.uniform(2, 12) for _ in range(3)]))
        if turn & 1:
            call("dBodyDisable", m.r64(geoms[3] + 0x18))
        for g in geoms:
            m.u32(g + FLAGS, m.r32(g + FLAGS) & ~(8 if rnd.random() < 0.15 else 0))        # some disabled
            m.u32(g + 0x68, rnd.choice((1, 3, 0xFFFFFFFF))), m.u32(g + 0x6C, rnd.choice((2, 1, 0xFFFFFFFF)))
        for space in spaces:
            for k in (0, 1, 2, 1, 0):
                call("dxSpace::getGeom", space, k)
        lone = box(0, 0, vector(3, 6), [9.0, 8.0, 7.0])
        user = [call("Pool_Alloc", pool) for _ in range(2)]
        call("ODE_GeomCustomInit", user[0], 3, spaces[0], 0)
        call("dInitUserGeom", user[1], 4, 0, 0)
        for g in user:
            m.u64(g + 0x28, m.r64(lone + 0x28)), m.u64(g + 0x30, m.r64(lone + 0x30))
            m.floats(g + 0x50, [-5, 5, -5, 5, -5, 5])
            call("dxUserGeom::computeAABB", g)
            call("dxUserGeom::AABBTest", g, lone, lone + 0x50)
        for first, second in ((spaces[0], lone), (lone, spaces[1]), (spaces[0], spaces[1]), (lone, geoms[0]), (user[1], lone),
                              (lone, lone), (geoms[1], geoms[1]), (user[0], user[1])):
            for limit in (64, 3):
                call("dCollide", first, second, limit, contacts, CONTACT_GEOM)
        call("dSpaceAdd", spaces[1], spaces[0])      # one space in the other, clean and then dirty again
        call("dCollide", spaces[1], lone, 64, contacts, CONTACT_GEOM)
        call("dGeomMoved", geoms[2])
        for space in spaces:
            call("dxSimpleSpace::cleanGeoms", space)
        call("dSpaceAdd", spaces[0], box(0, body(world, vector(3, 12), unit(4), [4, 4, 4], 5.0)[0], None, [3.0, 3.0, 3.0]))
        call("dCollide", lone, spaces[1], 64, contacts, CONTACT_GEOM)
        call("dGeomMoved", geoms[4])
        for space in spaces:
            call("dxSimpleSpace::cleanGeoms", space)
        call("dxSpace::remove", spaces[0], geoms[4])
        call("dSpaceAdd", spaces[0], geoms[4])
        call("dxSpace::remove", spaces[1], spaces[0])
        data = m.alloc(24, struct.pack("<i4xQi4x", 64, contacts, CONTACT_GEOM))
        call("dSpaceCollide2", spaces[0], spaces[0], data, at("space_geom_collider"))
        for space in spaces:
            call("dGeomMoved", space)
            call("dxSpace::computeAABB", space)
        call("dxSpace::computeAABB", m.alloc(0xA0))
        moved = geoms[-1]
        for g in geoms:
            call("dGeomMoved", g)      # its space was clean
        call("dxSpace::remove", m.r64(moved + 0x48), moved)
        call("dSpaceAdd", spaces[turn % 2], moved)

        transform = call("Pool_Alloc", pool)
        call("ODE_GeomTransformInit", transform, 0, 0)
        m.u64(transform + 0x28, m.r64(lone + 0x28)), m.u64(transform + 0x30, m.r64(lone + 0x30))
        call("dGeomTransformSetGeom", transform, geoms[1])
        call("ODE_GeomTransformSetRotation", transform, floats(*vector()), floats(1, 0, 0, 0, 1, 0, 0, 0, 1))
        call("dxGeomTransform::computeAABB", transform)
        call("dCollide", transform, geoms[2], 8, contacts, CONTACT_GEOM)
        # the game frees a geometry into its body's world's pool, so only a space of bodies' can destroy its own
        m.u32(spaces[0] + 0x80, 0)
        for space in spaces:
            call("dxSpace::clear", space)
        for copy in range(2):
            space = m.alloc(0xA0)
            call("dxSimpleSpace::dxSimpleSpace", space)
            m.u32(space + 0x80, copy)
            for k in range(copy, 2):
                call("dSpaceAdd", space, box(0, body(world, vector(3, 12), unit(4), [4, 4, 4], 5.0)[0], None, [3.0, 3.0, 3.0]))
            call("dxSpace::~dxSpace", space)
    for name, arguments in (("dxSimpleSpace::dxSimpleSpace", [m.alloc(0xA0)]), ("dCreateGeomClass", [klass])):
        call("dCloseODE")          # so that they fill the table of colliders, which is the game's own
        call(name, *arguments)
    if m.results[contact][0] and not m.results[contact][1]:
        m.results[contact][1].append("(everything but the field the game added, oneSided, is the source's)")
    return m
