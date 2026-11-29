// Prints the pseudocode of functions. Arguments: <function name (full, with ::) or hex address; several are joined with + (cmd splits at commas)> <out.c> [timeout seconds per function, default 120]
import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Symbol;
import java.io.*;

public class DecompileFunction extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        DecompInterface di = new DecompInterface();
        int timeout = a.length > 2 ? Integer.parseInt(a[2]) : 120;
        if (a.length > 2) {
            DecompileOptions o = new DecompileOptions();
            o.setMaxPayloadMBytes(512);  // very long functions (plugin installers of ~50 KB)
            di.setOptions(o);
        }
        di.openProgram(currentProgram);
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            for (String q : a[0].split("[,+]")) {
                Function fn = lookupFunction(q.trim());
                if (fn == null) { w.println("// not found: " + q); continue; }
                DecompileResults res = di.decompileFunction(fn, timeout, monitor);
                w.println("// " + fn.getName(true) + " @ " + fn.getEntryPoint());
                w.println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : "// failed: " + res.getErrorMessage());
            }
        }
        di.dispose();
    }

    private Function lookupFunction(String q) {
        if (q.matches("(0x)?[0-9a-fA-F]{6,8}")) return getFunctionContaining(toAddr(Long.parseLong(q.replace("0x", ""), 16)));  // an address inside a function works too
        for (Symbol s : currentProgram.getSymbolTable().getAllSymbols(true))
            if (s.getName(true).equals(q) && getFunctionAt(s.getAddress()) != null) return getFunctionAt(s.getAddress());
        return null;
    }
}
