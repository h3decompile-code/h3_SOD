// Export of every instruction's reference into a writable block (.data / .bss) with its access kind, one line per
// reference: function entry, instruction address, target address, R / W / RW / D (data, e.g. an address taken), block
// name. Used by tools/scripts/ai_globals.py (re/notes/ai-20.md) to list the state a call closure reads and writes.
// Argument: <out.csv>
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.*;
import java.io.*;

public class ExportGlobalAccess extends GhidraScript {
    @Override
    public void run() throws Exception {
        Listing listing = currentProgram.getListing();
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(getScriptArgs()[0]), "UTF-8"))) {
            w.println("func,ins,target,kind,block,mnemonic");
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                if (f.isExternal()) continue;
                for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
                    for (Reference r : ins.getReferencesFrom()) {
                        RefType t = r.getReferenceType();
                        if (t.isFlow()) continue;
                        Address to = r.getToAddress();
                        if (!to.isMemoryAddress()) continue;
                        MemoryBlock b = currentProgram.getMemory().getBlock(to);
                        if (b == null || !b.isWrite() || b.isExecute()) continue;
                        String k = t.isRead() && t.isWrite() ? "RW" : t.isWrite() ? "W" : t.isRead() ? "R" : "D";
                        w.println(f.getEntryPoint() + "," + ins.getAddress() + "," + to + "," + k + "," + b.getName()
                            + "," + ins.getMnemonicString());
                    }
                }
            }
        }
    }
}
