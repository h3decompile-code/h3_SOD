// Export of what a plugin DLL (HD Mod, SoD_SP) refers to in the game exe, per DLL function (JSONL).
// For each function of the DLL: the constants of its instructions that fall into the exe image (0x401000..0x6ad000:
// hook and patch addresses, called game functions, game globals), the strings it references (option names such as
// "HD.UI.Ext.SpellBook") and the DLL functions it calls. Used by tools/scripts/hd_dll_options.py to tie each injection
// of the patcher dump to the option whose name the installing function reads.
// Argument: <out dir>; writes <out dir>/<program name>.jsonl (several DLLs can be imported in one headless run).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.StringDataInstance;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class ExportDllExeRefs extends GhidraScript {
    private static final long EXE_LO = 0x401000L, EXE_HI = 0x6ad000L;

    @Override
    public void run() throws Exception {
        Listing listing = currentProgram.getListing();
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(new File(getScriptArgs()[0], currentProgram.getName() + ".jsonl")), "UTF-8"))) {
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                if (f.isExternal()) continue;
                List<String> exe = new ArrayList<>(), strs = new ArrayList<>(), calls = new ArrayList<>();
                for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
                    for (int i = 0; i < ins.getNumOperands(); i++) {
                        for (Object o : ins.getOpObjects(i)) {
                            if (o instanceof Scalar) {
                                long v = ((Scalar) o).getUnsignedValue();
                                if (v >= EXE_LO && v < EXE_HI) exe.add(String.format("%s:%x", ins.getAddress(), v));
                            }
                        }
                    }
                    for (Reference r : ins.getReferencesFrom()) {
                        Address to = r.getToAddress();
                        if (!to.isMemoryAddress()) continue;
                        if (r.getReferenceType().isCall()) {
                            Function c = getFunctionAt(to);
                            calls.add(c != null ? c.getName() + "@" + to : to.toString());
                            continue;
                        }
                        Data d = listing.getDataAt(to);
                        if (d != null && d.hasStringValue()) {
                            String s = StringDataInstance.getStringDataInstance(d).getStringValue();
                            if (s != null) strs.add(ins.getAddress() + ":" + s);
                        }
                    }
                }
                if (exe.isEmpty() && strs.isEmpty()) continue;
                w.print("{\"entry\":\"" + f.getEntryPoint() + "\",\"size\":" + f.getBody().getNumAddresses());
                w.print(",\"exe\":" + json(exe) + ",\"strings\":" + json(strs) + ",\"calls\":" + json(calls) + "}\n");
            }
        }
    }

    private static String json(List<String> l) {
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < l.size(); i++) {
            if (i > 0) b.append(',');
            b.append('"');
            for (char c : l.get(i).toCharArray()) {
                if (c == '"' || c == '\\') b.append('\\').append(c);
                else if (c < 0x20 || c > 0x7e) b.append(String.format("\\u%04x", (int) c));
                else b.append(c);
            }
            b.append('"');
        }
        return b.append(']').toString();
    }
}
