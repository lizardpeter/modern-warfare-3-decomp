/* The game's own layouts of ODE 0.5's structures, so that upstream's unmodified functions can run on the Store exe's
 * objects (tests/library/test_ode.py). Included before every source file: it takes the place of the parts of
 * <ode/contact.h>, ode/src/objects.h and ode/src/joint.h that define them. Definitions come from the Xbox 360 PDB
 * (analysis/iw5mp_xenon/pdb/types.h), widened to 64-bit pointers and checked against the Store exe's own accesses
 * (docs/external-libraries.md). Fields that the game removed are static members: upstream's code still compiles, and
 * no function that reads them is tested.
 *
 * Derived from the Open Dynamics Engine, Copyright (C) 2001,2002 Russell L. Smith, under its BSD-style license
 * (external/ode-0.5.0/LICENSE-BSD.TXT). */
#ifndef IW5_ODE_LAYOUT_H
#define IW5_ODE_LAYOUT_H

#include <ode/common.h>

/* <ode/contact.h>: contact positions and normals have three floats, and surface flags in place of the geometries */
#define _ODE_CONTACT_H_
#ifdef __cplusplus
extern "C" {
#endif
enum {
  dContactMu2 = 0x001, dContactFDir1 = 0x002, dContactBounce = 0x004, dContactSoftERP = 0x008, dContactSoftCFM = 0x010,
  dContactMotion1 = 0x020, dContactMotion2 = 0x040, dContactSlip1 = 0x080, dContactSlip2 = 0x100,
  dContactApprox0 = 0x0000, dContactApprox1_1 = 0x1000, dContactApprox1_2 = 0x2000, dContactApprox1 = 0x3000
};
typedef struct dSurfaceParameters {
  int mode;
  dReal mu, mu2, bounce, bounce_vel, soft_erp, soft_cfm, motion1, motion2, slip1, slip2;
} dSurfaceParameters;
typedef struct dContactGeom {
  dReal pos[3];
  dReal normal[3];
  dReal depth;
  int surfFlags;
#ifdef __cplusplus
  inline static dGeomID g1, g2; /* removed by the game */
#endif
} dContactGeom;
typedef struct dContact {
  dSurfaceParameters surface;
  dContactGeom geom;
  dVector3 fdir1;
} dContact;
#ifdef __cplusplus
}

/* <ode/collision.h>: the game's geometry classes are the box, the transform, the simple space and six user classes */
#include <ode/collision.h>
#define dBoxClass 0
#define dGeomTransformClass 1
#define dFirstSpaceClass 2
#define dSimpleSpaceClass 2
#define dLastSpaceClass 2
#define dFirstUserClass 3
#define dGeomNumClasses 9

/* ode/src/objects.h: next and tome before world; position to angular velocity together at the end of a body */
#define _ODE_OBJECT_H_
#include <ode/memory.h>
#include <ode/mass.h>
#include "../../ode-0.5.0/ode/src/array.h"

enum {
  dxBodyFlagFiniteRotation = 1, dxBodyFlagFiniteRotationAxis = 2, dxBodyDisabled = 4, dxBodyNoGravity = 8, dxBodyAutoDisable = 16
};
struct dBase {
  void *operator new (size_t size) { return dAlloc (size); }
  void operator delete (void *ptr, size_t size) { dFree (ptr,size); }
  void *operator new[] (size_t size) { return dAlloc (size); }
  void operator delete[] (void *ptr, size_t size) { dFree (ptr,size); }
};
struct dObject : public dBase {
  dObject *next;
  dObject **tome;
  void *userdata;
  int tag;
  dxWorld *world;
};
struct dxAutoDisable {
  dReal linear_threshold, angular_threshold, idle_time;
  int idle_steps;
};
struct dxQuickStepParameters {
  int num_iterations;
  dReal w;
};
struct dxContactParameters {
  dReal max_vel, min_depth;
};
struct dxBody : public dObject {
  dxJointNode *firstjoint;
  int flags;
  dGeomID geom;
  dMass mass;
  dMatrix3 invI;
  dReal invMass;
  dVector3 facc, tacc;
  dVector3 finite_rot_axis;
  dxAutoDisable adis;
  dReal adis_timeleft;
  int adis_stepsleft;
  dVector3 pos;
  dQuaternion q;
  dMatrix3 R;
  dVector3 lvel, avel;
};
struct dxWorld : public dBase {
  dxBody *firstbody;
  dxJoint *firstjoint;
  int nb, nj;
  dVector3 gravity;
  dReal global_erp, global_cfm;
  dxQuickStepParameters qs;
  dxContactParameters contactp;
  dxAutoDisable adis;
  int adis_flag;
  int unused[2];                  /* the Xbox 360 has seconds, allowDelete, isStepping and useWorkerCmd here */
  int worldIndex;
  float angularVelocityMax;
  /* at 0x70: the solver's 576 rows of 0x90 bytes and their order, 0x14D70 bytes with the rest of the world */
};

/* ode/src/joint.h: a type number for the function table, a tag in each node, no feedback and no saved lambda */
#define _ODE_JOINT_H_
#include "../../ode-0.5.0/ode/src/obstack.h"
enum { dJOINT_INGROUP = 1, dJOINT_REVERSE = 2, dJOINT_TWOBODIES = 4 };
struct dxJointNode {
  dxJoint *joint;
  dxBody *body;
  int bodyTag;
  dxJointNode *next;
};
struct dxJoint : public dObject {
  struct Info1 {
    int m, nub;
  };
  struct Info2 {
    dReal fps, erp;
    dReal *J1l, *J1a, *J2l, *J2a;
    int rowskip;
    dReal *c, *cfm;
    dReal *lo, *hi;
    unsigned int *oneSided;
    int *findex;
  };
  typedef void init_fn (dxJoint *joint);
  typedef void getInfo1_fn (dxJoint *joint, Info1 *info);
  typedef void getInfo2_fn (dxJoint *joint, Info2 *info);
  struct Vtable {
    int size;
    init_fn *init;
    getInfo1_fn *getInfo1;
    getInfo2_fn *getInfo2;
    int typenum;
  };
  int type;
  int flags;
  dxJointNode node[2];
  inline static Vtable *vtable;          /* removed by the game */
  inline static dJointFeedback *feedback;
  inline static dReal lambda[6];
};
struct dxJointGroup : public dBase {
  unsigned int useCount, max;
  struct dxJointContact *joints;
  inline static int num;               /* removed by the game */
  inline static dObStack stack;
};
struct dxJointLimitMotor {
  dReal vel, fmax, lostop, histop, fudge_factor, normal_cfm, stop_erp, stop_cfm, bounce;
  int limit;
  dReal limit_err;
  void init (dxWorld *);
  void set (int num, dReal value);
  dReal get (int num);
  int testRotationalLimit (dReal angle);
  int addLimot (dxJoint *joint, dxJoint::Info2 *info, int row, dVector3 ax1, int rotational);
};
struct dxJointBall : public dxJoint {
  dVector3 anchor1, anchor2;
};
struct dxJointHinge : public dxJoint {
  dVector3 anchor1, anchor2, axis1, axis2;
  dQuaternion qrel;
  dxJointLimitMotor limot;
};
struct dxJointUniversal : public dxJoint {
  dVector3 anchor1, anchor2, axis1, axis2;
  dQuaternion qrel1, qrel2;
  dxJointLimitMotor limot1, limot2;
};
struct dxJointSlider : public dxJoint {
  dVector3 axis1;
  dQuaternion qrel;
  dVector3 offset;
  dxJointLimitMotor limot;
};
struct dxJointContact : public dxJoint {
  int the_m;
  dContact contact;
};
struct dxJointHinge2 : public dxJoint {  /* the game has none */
  dVector3 anchor1, anchor2, axis1, axis2;
  dReal c0, s0;
  dVector3 v1, v2;
  dxJointLimitMotor limot1, limot2;
  dReal susp_erp, susp_cfm;
};
struct dxJointAMotor : public dxJoint {
  int num, mode, rel[3];
  dVector3 axis[3];
  dxJointLimitMotor limot[3];
  dVector3 reference1, reference2;
  inline static dReal angle[3];          /* removed by the game */
};
struct dxJointFixed : public dxJoint {
  dQuaternion qrel;
  dVector3 offset;
};
struct dxJointNull : public dxJoint {
};
extern struct dxJoint::Vtable __dball_vtable, __dhinge_vtable, __duniversal_vtable, __dslider_vtable, __dcontact_vtable,
    __dhinge2_vtable, __damotor_vtable, __dfixed_vtable, __dnull_vtable;

/* offsets the Store exe's own functions use */
#define AT(type, field, offset) static_assert (__builtin_offsetof (type, field) == offset, #type "." #field)
AT (dObject, world, 0x20);              /* ODE_BodyInit */
AT (dxBody, firstjoint, 0x28);          /* dJointAttach */
AT (dxBody, flags, 0x30);               /* dBodyDisable */
AT (dxBody, geom, 0x38);                /* ODE_BodyGetFirstGeom */
AT (dxBody, mass, 0x40);                /* dBodyGetMass */
AT (dxBody, invI, 0x84);                /* dBodySetMass */
AT (dxBody, invMass, 0xB4);
AT (dxBody, facc, 0xB8);                /* dBodyAddForceAtPos */
AT (dxBody, tacc, 0xC8);
AT (dxBody, finite_rot_axis, 0xD8);     /* dBodySetFiniteRotationMode */
AT (dxBody, adis, 0xE8);                /* dBodyEnable */
AT (dxBody, pos, 0x100);                /* dBodyGetPosition */
AT (dxBody, q, 0x110);                  /* dBodyGetQuaternion */
AT (dxBody, R, 0x120);                  /* dBodyGetRotation */
AT (dxBody, lvel, 0x150);               /* dBodyGetLinearVel */
AT (dxBody, avel, 0x160);               /* dBodyGetAngularVel */
static_assert (sizeof (dxBody) == 0x170, "dxBody"); /* ODE_BodyInit's memset */
AT (dxWorld, gravity, 0x18);            /* dWorldSetGravity */
AT (dxWorld, global_erp, 0x28);         /* dWorldSetERP */
AT (dxWorld, qs, 0x30);                 /* dWorldSetQuickStepNumIterations */
AT (dxWorld, contactp, 0x38);           /* dWorldSetContactMaxCorrectingVel */
AT (dxWorld, adis, 0x40);               /* dWorldSetAutoDisableLinearThreshold */
AT (dxWorld, adis_flag, 0x50);          /* dWorldSetAutoDisableFlag */
AT (dxWorld, worldIndex, 0x5C);         /* Phys_GeomFree */
AT (dxWorld, angularVelocityMax, 0x60); /* ODE_WorldSetAngularVelocityMax */
AT (dxJoint, flags, 0x2C);              /* dJointAttach */
AT (dxJoint, node[0].body, 0x38);
AT (dxJoint, node[1].body, 0x58);
AT (dxJointHinge, limot, 0xC0);         /* dJointSetHingeParam */
AT (dxJointAMotor, limot, 0xB4);        /* dJointSetAMotorParam */
AT (dxJointAMotor, axis, 0x84);         /* dJointSetAMotorAxis */
AT (dxJointContact, contact, 0x74);     /* dJointCreateContact */
static_assert (sizeof (dxJointContact) == 0xD0, "dxJointContact"); /* dJointGroupEmpty */
#undef AT
#endif
#endif
