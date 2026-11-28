"""The lifecycle placeholders are exported no-ops."""
PATCH = "lifecycle"
BUILDS = ["iw5mp_ship"]

def check_lifecycle_placeholders(ctx):
    for name in ("Enhanced_Init", "Enhanced_OnEngineReady"):
        assert name in ctx.recon.exports, name
        result, _, writes, calls = ctx.m.call(ctx.recon.exports[name], [], "void")
        assert not isinstance(result, str), (name, result)
        assert not writes and not calls and not ctx.m.imports_called, name

CHECKS = [check_lifecycle_placeholders]
