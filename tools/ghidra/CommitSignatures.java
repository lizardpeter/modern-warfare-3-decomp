// Commit the decompiler's own parameter and return types for every function in the given ranges, so that their
// callers are decompiled with the right argument lists.
// Args: <passes> <start end> [<start end> ...]  (hex VAs, end exclusive)
//
// Why: without committed signatures the decompiler guesses each call's arguments from the caller alone, and in the
// zone loaders it drops arguments still in a register from an earlier statement (in MW2019, where this script comes
// from, 459 of 8,393 loader calls). The loader translation runs the decompiled C, so those calls must be complete
// (docs/assets/loader-translation.md). Runs inside the -readOnly decompile session: the changes only affect that
// session's decompilation, for every function, not just the ones in the ranges.
//
// Returns the callee's own body hides (IW5's Store build): DB_AllocStreamPos (140111070) ends `mov [pos], rax; ret`,
// so its decompiler prototype is void, and the 1,277 loader calls that use the new position read it as
// `extraout_RAX`, which the translation cannot follow. After each pass, every `extraout_<reg>` a function in the
// ranges reads after a call is traced to that call (its INDIRECT's effect op); the callee gets a return of the
// register's size, kept from then on (later passes commit its parameters only), and the next pass's callers see it.
//@category IW5
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.data.Undefined;
import ghidra.program.model.pcode.HighSymbol;
import ghidra.program.model.pcode.PcodeOp;
import ghidra.program.model.pcode.Varnode;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;
import ghidra.program.model.pcode.HighFunction;
import ghidra.program.model.pcode.HighFunctionDBUtil;
import ghidra.program.model.pcode.HighFunctionDBUtil.ReturnCommitOption;
import ghidra.program.model.symbol.SourceType;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public class CommitSignatures extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		int passes = Integer.parseInt(args[0]);
		AddressSet set = new AddressSet();
		for (int k = 1; k + 1 < args.length; k += 2) {
			set.add(toAddr(Long.parseUnsignedLong(args[k], 16)), toAddr(Long.parseUnsignedLong(args[k + 1], 16) - 1));
		}
		DecompInterface ifc = new DecompInterface();
		ifc.setOptions(new DecompileOptions());
		ifc.toggleCCode(false);
		ifc.toggleSyntaxTree(true);
		ifc.setSimplificationStyle("decompile");
		if (!ifc.openProgram(currentProgram)) {
			throw new IllegalStateException("decompiler failed to open program: " + ifc.getLastMessage());
		}
		List<Function> order = new ArrayList<>();
		Set<Function> seen = new HashSet<>();
		FunctionIterator all = currentProgram.getFunctionManager().getFunctions(set, true);
		while (all.hasNext()) {
			postOrder(all.next(), set, seen, order);
		}
		Set<Function> returns = new HashSet<>();   // callees given a return from their callers' extraout reads
		for (int pass = 1; pass <= passes; pass++) {
			int done = 0, failed = 0, newReturns = 0;
			for (Function f : order) {
				if (monitor.isCancelled()) {
					break;
				}
				DecompileResults r = ifc.decompileFunction(f, 60, monitor);
				HighFunction h = r == null ? null : r.getHighFunction();
				if (h == null) {
					failed++;
					continue;
				}
				int tx = currentProgram.startTransaction("commit signature");
				try {
					ReturnCommitOption ret = returns.contains(f) ? ReturnCommitOption.NO_COMMIT : ReturnCommitOption.COMMIT;
					HighFunctionDBUtil.commitParamsToDatabase(h, true, ret, SourceType.ANALYSIS);
					done++;
				} catch (Exception e) {
					failed++;
				} finally {
					currentProgram.endTransaction(tx, true);
				}
				newReturns += extraoutReturns(h, returns);
			}
			println(String.format("CommitSignatures pass %d: %d committed, %d failed, %d returns from extraout reads",
				pass, done, failed, newReturns));
		}
		ifc.dispose();
	}

	/** Give a return to each callee whose value this function reads after the call as `extraout_<reg>`. */
	private int extraoutReturns(HighFunction h, Set<Function> returns) {
		int added = 0;
		java.util.Iterator<HighSymbol> it = h.getLocalSymbolMap().getSymbols();
		while (it.hasNext()) {
			HighSymbol sym = it.next();
			if (!sym.getName().startsWith("extraout_") || sym.getHighVariable() == null) {
				continue;
			}
			for (Varnode vn : sym.getHighVariable().getInstances()) {
				PcodeOp def = vn.getDef();
				if (def == null || def.getOpcode() != PcodeOp.INDIRECT || !vn.isRegister()) {
					continue;
				}
				PcodeOp effect = h.getOpRef((int) def.getInput(1).getOffset());
				if (effect == null || effect.getOpcode() != PcodeOp.CALL) {
					continue;
				}
				Address target = effect.getInput(0).getAddress();
				Function callee = getFunctionAt(target);
				// the return register only (the symbol is named for the register it was left in; a partial access of
				// a wider register may have no register of its own size, so the name is what is checked)
				if (callee == null || returns.contains(callee) || !sym.getName().matches("extraout_([RE]AX|AX|AL)(_\\d+)?")) {
					continue;
				}
				int tx = currentProgram.startTransaction("extraout return");
				try {
					callee.setReturnType(Undefined.getUndefinedDataType(vn.getSize()), SourceType.ANALYSIS);
					returns.add(callee);
					added++;
				} catch (Exception e) {
					println("extraout return for " + callee.getEntryPoint() + " failed: " + e);
				} finally {
					currentProgram.endTransaction(tx, true);
				}
			}
		}
		return added;
	}

	/** Callees (inside the ranges) before the function itself; iterative, as call chains can be deep. */
	private void postOrder(Function root, AddressSet set, Set<Function> seen, List<Function> order) {
		if (!seen.add(root)) {
			return;
		}
		List<Object[]> stack = new ArrayList<>();
		stack.add(new Object[] { root, new ArrayList<>(root.getCalledFunctions(monitor)).iterator() });
		while (!stack.isEmpty()) {
			Object[] top = stack.get(stack.size() - 1);
			@SuppressWarnings("unchecked")
			java.util.Iterator<Function> it = (java.util.Iterator<Function>) top[1];
			if (it.hasNext()) {
				Function c = it.next();
				if (set.contains(c.getEntryPoint()) && seen.add(c)) {
					stack.add(new Object[] { c, new ArrayList<>(c.getCalledFunctions(monitor)).iterator() });
				}
			} else {
				order.add((Function) top[0]);
				stack.remove(stack.size() - 1);
			}
		}
	}
}
