// Decompile one shard of the program's functions to JSONL.
// Args: <out.jsonl> <shard-index> <shard-count> [timeout-seconds]
//
// Each decompiled function also gets "globals": the decompiler's own data type for every global it reads or writes
// ([name, hex address, HighVariable kind, type, size]), and "ptradd": the element size of every pointer addition whose
// base is a global. The C text does not declare globals, and their types decide what the C means (`DAT_x + 0x1a` is
// 0x68 bytes when the decompiler typed DAT_x `int *`). The zone-loader translation needs both
// (docs/assets/loader-translation.md); publish.py writes them as `// global` and `// ptradd` lines.
//@category IW5
import java.io.BufferedWriter;
import java.io.File;
import java.io.FileWriter;
import java.io.Writer;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Iterator;
import java.util.Set;

import com.google.gson.JsonArray;
import com.google.gson.JsonObject;

import ghidra.app.decompiler.ClangNode;
import ghidra.app.decompiler.ClangVariableToken;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;
import ghidra.program.model.pcode.HighFunction;
import ghidra.program.model.pcode.HighGlobal;
import ghidra.program.model.pcode.HighVariable;
import ghidra.program.model.pcode.PcodeOp;
import ghidra.program.model.pcode.PcodeOpAST;
import ghidra.program.model.pcode.Varnode;

public class Decompile extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		File out = new File(args[0]);
		int shard = Integer.parseInt(args[1]);
		int shards = Integer.parseInt(args[2]);
		int timeout = args.length > 3 ? Integer.parseInt(args[3]) : 90;

		DecompInterface ifc = new DecompInterface();
		ifc.setOptions(new DecompileOptions());
		ifc.toggleCCode(true);
		// the syntax tree carries the decompiler's types (HighFunction, the variable tokens' varnodes): without it the
		// "globals" and "ptradd" records are empty
		ifc.toggleSyntaxTree(true);
		ifc.setSimplificationStyle("decompile");
		if (!ifc.openProgram(currentProgram)) {
			throw new IllegalStateException("decompiler failed to open program: " + ifc.getLastMessage());
		}

		int i = 0, ok = 0, failed = 0;
		long t0 = System.currentTimeMillis();
		try (Writer w = new BufferedWriter(new FileWriter(out))) {
			FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
			while (it.hasNext()) {
				monitor.checkCancelled();
				Function f = it.next();
				if (f.isExternal() || f.isThunk() || (i++ % shards) != shard) {
					continue;
				}
				JsonObject o = new JsonObject();
				o.addProperty("va", String.format("%08X", f.getEntryPoint().getOffset()));
				o.addProperty("name", f.getName(true));
				DecompileResults r = ifc.decompileFunction(f, timeout, monitor);
				if (r != null && r.decompileCompleted() && r.getDecompiledFunction() != null) {
					o.addProperty("c", r.getDecompiledFunction().getC());
					o.add("globals", globals(r));
					o.add("ptradd", pointerAdds(r.getHighFunction()));
					ok++;
				}
				else {
					o.addProperty("error", r == null ? "null result" : r.getErrorMessage());
					failed++;
				}
				w.write(o.toString() + "\n");
				if ((ok + failed) % 1000 == 0) {
					w.flush();   // keep partial output useful if the job is stopped
					println(String.format("shard %d: %d ok, %d failed, %ds", shard, ok, failed,
							(System.currentTimeMillis() - t0) / 1000));
				}
			}
		}
		ifc.dispose();
		println(String.format("shard %d done: %d ok, %d failed", shard, ok, failed));
	}

	/** Every variable token whose storage is memory or that is a HighGlobal: [name, address, kind, type, size]. */
	private static JsonArray globals(DecompileResults r) {
		JsonArray g = new JsonArray();
		Set<String> seen = new HashSet<>();
		ArrayList<ClangNode> toks = new ArrayList<>();
		r.getCCodeMarkup().flatten(toks);
		for (ClangNode n : toks) {
			if (!(n instanceof ClangVariableToken)) {
				continue;
			}
			ClangVariableToken t = (ClangVariableToken) n;
			Varnode vn = t.getVarnode();
			HighVariable hv = t.getHighVariable();
			if (vn == null && hv != null) {
				vn = hv.getRepresentative();
			}
			boolean mem = vn != null && vn.getAddress().isMemoryAddress();
			if (!mem && !(hv instanceof HighGlobal)) {
				continue;
			}
			String key = t.getText() + "|" + (hv == null ? "" : hv.getDataType().getDisplayName());
			if (!seen.add(key)) {
				continue;
			}
			JsonArray e = new JsonArray();
			e.add(t.getText());
			e.add(vn == null ? "" : vn.getAddress().toString());
			e.add(hv == null ? "" : hv.getClass().getSimpleName());
			e.add(hv == null ? "" : hv.getDataType().getDisplayName());
			e.add(hv == null ? 0 : hv.getDataType().getLength());
			g.add(e);
		}
		return g;
	}

	/** PTRADD / PTRSUB ops whose base is a memory address: [op, base, constant index or -1, element size]. */
	private static JsonArray pointerAdds(HighFunction hf) {
		JsonArray pa = new JsonArray();
		if (hf == null) {
			return pa;
		}
		Iterator<PcodeOpAST> ops = hf.getPcodeOps();
		while (ops.hasNext()) {
			PcodeOpAST op = ops.next();
			int oc = op.getOpcode();
			if (oc != PcodeOp.PTRADD && oc != PcodeOp.PTRSUB) {
				continue;
			}
			Varnode base = op.getInput(0);
			if (base == null || !base.getAddress().isMemoryAddress()) {
				continue;
			}
			JsonArray e = new JsonArray();
			e.add(oc == PcodeOp.PTRADD ? "PTRADD" : "PTRSUB");
			e.add(base.getAddress().toString());
			e.add(op.getInput(1).isConstant() ? op.getInput(1).getOffset() : -1);
			e.add(oc == PcodeOp.PTRADD ? op.getInput(2).getOffset() : 1);
			pa.add(e);
		}
		return pa;
	}
}
