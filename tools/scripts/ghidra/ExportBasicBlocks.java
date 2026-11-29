// Export of every function's basic blocks and its comparison constants (the verification block, docs/status.md).
// Arguments: <blocks.csv> <cmps.csv>
// blocks.csv: func,start,end,flow,ins,calls  (calls: the block's direct call targets, hex or an import's name;
//   end exclusive; flow of the block's last instruction: C conditional jump,
//   J unconditional jump, X computed jump (a switch), R return / terminator, F fall-through or call)
// cmps.csv: func,addr,mnem,op,imm,bits  (CMP / TEST with a constant operand, and SUB / ADD / DEC / AND with a
//   constant when a conditional jump follows: MSVC switch chains `sub eax, K; je`). imm is signed decimal.
// Blocks are Ghidra's SimpleBlockModel blocks inside each function's body; a block shared by two functions is
// written once per function.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.block.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;
import ghidra.program.model.symbol.FlowType;
import java.io.*;

public class ExportBasicBlocks extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        Listing listing = currentProgram.getListing();
        SimpleBlockModel model = new SimpleBlockModel(currentProgram);
        try (PrintWriter bw = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[0]), "UTF-8"));
             PrintWriter cw = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            bw.println("func,start,end,flow,ins,calls");
            cw.println("func,addr,mnem,op,imm,bits");
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                if (f.isExternal()) continue;
                String fe = String.format("0x%08x", f.getEntryPoint().getOffset());
                CodeBlockIterator it = model.getCodeBlocksContaining(f.getBody(), monitor);
                while (it.hasNext()) {
                    CodeBlock b = it.next();
                    Instruction last = null;
                    int n = 0;
                    StringBuilder calls = new StringBuilder();
                    for (Instruction ins : listing.getInstructions(b, true)) {
                        last = ins;
                        n++;
                        if (!ins.getFlowType().isCall()) continue;
                        java.util.LinkedHashSet<String> targets = new java.util.LinkedHashSet<>();
                        for (Address to : ins.getFlows()) targets.add(Target(to));
                        for (ghidra.program.model.symbol.Reference r : ins.getReferencesFrom())
                            if (r.getReferenceType().isCall() || r.getToAddress().isExternalAddress())
                                targets.add(Target(r.getToAddress()));
                        for (String t : targets) calls.append(calls.length() > 0 ? " " : "").append(t);
                    }
                    if (last == null) continue;
                    FlowType ft = last.getFlowType();
                    String flow = ft.isComputed() && ft.isJump() ? "X" : ft.isConditional() ? "C" : ft.isJump() ? "J"
                            : ft.isTerminal() ? "R" : "F";
                    bw.printf("%s,0x%08x,0x%08x,%s,%d,%s%n", fe, b.getFirstStartAddress().getOffset(),
                              b.getMaxAddress().getOffset() + 1, flow, n, calls);
                }
                Instruction prev = null;
                for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
                    if (prev != null) Cmp(cw, fe, prev, ins.getFlowType().isConditional());
                    prev = ins;
                }
                if (prev != null) Cmp(cw, fe, prev, false);
            }
        }
    }

    // A call target: a function's entry (hex), or an imported function's name.
    private String Target(Address to) {
        if (to.isExternalAddress()) {
            ghidra.program.model.symbol.Symbol s = currentProgram.getSymbolTable().getPrimarySymbol(to);
            return s != null ? s.getName() : "ext";
        }
        Function t = getFunctionAt(to);
        if (t != null && t.isThunk() && t.getThunkedFunction(true) != null) {
            Function e = t.getThunkedFunction(true);
            if (e.isExternal()) return e.getName();
        }
        return String.format("%x", to.getOffset());
    }

    private void Cmp(PrintWriter w, String fe, Instruction ins, boolean jccNext) {
        String m = ins.getMnemonicString();
        boolean always = m.equals("CMP") || m.equals("TEST");
        boolean chain = jccNext && (m.equals("SUB") || m.equals("ADD") || m.equals("DEC") || m.equals("AND"));
        if (!always && !chain) return;
        long imm = 0;
        boolean found = m.equals("DEC");
        if (found) imm = 1;
        for (int i = 1; i < ins.getNumOperands() && !found; i++) {
            Scalar s = ins.getScalar(i);
            if (s != null) { imm = s.getSignedValue(); found = true; }
        }
        if (!found) return;
        String op = ins.getDefaultOperandRepresentation(0).replace(',', ';').replace('"', '\'');
        int bits = 32;
        Register r = ins.getRegister(0);
        if (r != null) bits = r.getBitLength();
        else if (op.startsWith("byte")) bits = 8;
        else if (op.startsWith("word")) bits = 16;
        w.printf("%s,0x%08x,%s,%s,%d,%d%n", fe, ins.getAddress().getOffset(), m, op, imm, bits);
    }
}
