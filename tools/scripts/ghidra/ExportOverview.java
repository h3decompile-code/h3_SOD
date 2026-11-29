// Export of a program overview: functions (CSV), classes from RTTI, summary.
// Usage: ghidra-headless.cmd <proj> H3 -process Heroes3.exe -noanalysis -readOnly
//         -scriptPath tools\scripts\ghidra -postScript ExportOverview.java <outDir>
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class ExportOverview extends GhidraScript {
    @Override
    public void run() throws Exception {
        File out = new File(getScriptArgs()[0]);
        out.mkdirs();
        Listing listing = currentProgram.getListing();
        FunctionManager fm = currentProgram.getFunctionManager();

        int total = 0, named = 0, thunks = 0;
        long bytes = 0;
        try (PrintWriter w = new PrintWriter(new FileWriter(new File(out, "functions.csv")))) {
            w.println("address,size,name,namespace,thunk,calling_convention,callers");
            for (Function f : fm.getFunctions(true)) {
                if (f.isExternal()) continue;
                total++;
                long sz = f.getBody().getNumAddresses();
                bytes += sz;
                if (f.isThunk()) thunks++;
                if (f.getSymbol().getSource() != SourceType.DEFAULT) named++;
                int callers = f.getSymbol().getReferenceCount();
                w.printf("0x%s,%d,\"%s\",\"%s\",%b,%s,%d%n",
                    f.getEntryPoint().toString(), sz, f.getName(),
                    f.getParentNamespace().getName(true), f.isThunk(),
                    f.getCallingConventionName(), callers);
            }
        }

        // Classes recovered from RTTI (RTTI Type Descriptor / vftable).
        SymbolTable st = currentProgram.getSymbolTable();
        TreeMap<String, String> classes = new TreeMap<>();
        for (Symbol s : st.getAllSymbols(true)) {
            String n = s.getName();
            if (n.startsWith("RTTI_Type_Descriptor") || n.equals("vftable") || n.startsWith("vftable")) {
                String ns = s.getParentNamespace().getName(true);
                String prev = classes.getOrDefault(ns, "");
                classes.put(ns, prev + (n.startsWith("vftable") ? " vftable@" + s.getAddress() : " rtti"));
            }
        }
        try (PrintWriter w = new PrintWriter(new FileWriter(new File(out, "rtti_classes.txt")))) {
            for (Map.Entry<String, String> e : classes.entrySet()) w.println(e.getKey() + "\t" + e.getValue().trim());
        }

        int strings = 0;
        for (Data d : listing.getDefinedData(true)) if (d.hasStringValue()) strings++;

        try (PrintWriter w = new PrintWriter(new FileWriter(new File(out, "summary.txt")))) {
            w.printf("functions=%d named=%d thunks=%d code_bytes=%d%n", total, named, thunks, bytes);
            w.printf("rtti_classes=%d strings=%d%n", classes.size(), strings);
        }
        println("exported to " + out);
    }
}
