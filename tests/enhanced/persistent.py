"""The exe and the enhanced DLL in a machine that keeps its state between calls, for code used in sequences (a stream, a key)."""
import hashlib
import sys

from harness import original_exe, symbols

ROOT = symbols.ROOT
sys.path.insert(0, str(ROOT / "tests" / "library"))
from replay import ARGS, Replay  # noqa: E402


class Machine(Replay):
    def __init__(self, ctx):
        super().__init__(original_exe(ctx.build), (ROOT / "build" / ctx.build / "enhanced" / "recon.dll", {}, {}, None), {})
        self.ctx, self.draws = ctx, 0

    def _model(self, name):
        if name == "BCryptGenRandom":  # the same bytes in every run
            size = self.mu.reg_read(ARGS[2]) & 0xFFFFFFFF
            self.draws += 1
            self.write(self.mu.reg_read(ARGS[1]), hashlib.shake_128(b"%d" % self.draws).digest(size))
            return 0
        return super()._model(name)

    def library(self, name, enhanced):
        """A library function by its name in records/library.tsv."""
        if enhanced and f"lib_{name}" in self.ctx.recon.exports:
            return self.ctx.recon.exports[f"lib_{name}"]
        return symbols.resolve(self.ctx.build, f"lib_{name}")[0]
