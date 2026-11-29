// Rollback of erroneous function markup. Arguments: <fixes.csv> <report.txt>
// CSV: address,action,arg,reason
//   reset       — name and signature -> default (only if they are IMPORTED; manual ones are not touched);
//                 lines containing arg are removed from the comment (if arg is given);
//   dropcomment — lines containing arg are removed from the comment.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.Undefined4DataType;
import ghidra.program.model.listing.*;
import ghidra.program.model.listing.Function.FunctionUpdateType;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ResetFunctions extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        try (PrintWriter rep = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            List<String> lines = Files.readAllLines(Paths.get(a[0]));
            for (String line : lines.subList(1, lines.size())) {
                if (line.trim().isEmpty()) continue;
                String[] f = line.split(",", 4);
                Function fn = getFunctionAt(toAddr(Long.parseLong(f[0].replace("0x", ""), 16)));
                if (fn == null) { rep.println("NOFUNC " + f[0]); continue; }
                String before = fn.getName(true);
                if ("reset".equals(f[1])) {
                    if (fn.getSymbol().getSource() == SourceType.IMPORTED) {
                        fn.getSymbol().setNameAndNamespace(SymbolUtilities.getDefaultFunctionName(fn.getEntryPoint()),
                            currentProgram.getGlobalNamespace(), SourceType.DEFAULT);
                    }
                    if (fn.getSignatureSource() == SourceType.IMPORTED) {
                        fn.updateFunction("unknown", new ReturnParameterImpl(Undefined4DataType.dataType, currentProgram),
                            new ArrayList<Variable>(), FunctionUpdateType.DYNAMIC_STORAGE_ALL_PARAMS, true, SourceType.DEFAULT);
                    }
                }
                if (f.length > 2 && !f[2].isEmpty()) dropLines(fn, f[2]);
                rep.println(f[1].toUpperCase() + " " + f[0] + " " + before + " -> " + fn.getName(true) + (f.length > 3 ? "  (" + f[3] + ")" : ""));
            }
        }
    }

    private void dropLines(Function fn, String needle) {
        String c = fn.getComment();
        if (c == null) return;
        StringBuilder sb = new StringBuilder();
        for (String l : c.split("\n")) if (!l.contains(needle)) sb.append(sb.length() > 0 ? "\n" : "").append(l);
        fn.setComment(sb.length() == 0 ? null : sb.toString());
    }
}
