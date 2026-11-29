// Labels and types of global data from CSV. Arguments: <labels.csv> <report.txt>
// CSV: address,name,type,comment. name is the full path (h3::g_lods); type is a C type as in DefineStructs (h3::H3Lod[8],
// int*, h3::H3LodSearchMode[4], empty = no type). The data under the type is cleared and created anew; the label is set as primary.
// With -readOnly it is a dry run.
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.regex.*;

public class ApplyDataLabels extends GhidraScript {
    private final Map<String, DataType> index = new HashMap<>();
    private DataTypeManager dtm;

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        dtm = currentProgram.getDataTypeManager();
        Iterator<DataType> it = dtm.getAllDataTypes();
        while (it.hasNext()) {
            DataType dt = it.next();
            String cat = dt.getCategoryPath().getPath();
            if (cat.startsWith("/h3types.pdb")) {
                String ns = cat.substring("/h3types.pdb".length()).replaceFirst("^/", "").replace("/", "::");
                index.put((ns.isEmpty() ? "" : ns + "::") + dt.getName(), dt);
            }
            index.putIfAbsent(dt.getName(), dt);
        }
        List<String> lines = Files.readAllLines(Paths.get(a[0]), java.nio.charset.StandardCharsets.UTF_8);
        try (PrintWriter rep = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            for (String line : lines.subList(1, lines.size())) {
                if (line.trim().isEmpty()) continue;
                String[] f = line.split(",", 4);
                Address at = toAddr(Long.decode(f[0]));
                String full = f[1];
                int sep = full.lastIndexOf("::");
                Namespace ns = sep < 0 ? currentProgram.getGlobalNamespace()
                    : NamespaceUtils.createNamespaceHierarchy(full.substring(0, sep), null, currentProgram, SourceType.IMPORTED);
                String simple = full.substring(sep + 2);
                boolean has = false;
                for (Symbol s : currentProgram.getSymbolTable().getSymbols(at)) if (s.getName(true).equals(full)) { has = true; s.setPrimary(); }
                if (!has) currentProgram.getSymbolTable().createLabel(at, simple, ns, SourceType.IMPORTED).setPrimary();
                if (!f[2].isEmpty()) {
                    DataType t = resolve(f[2].trim());
                    if (t == null) { rep.println("UNRESOLVED " + f[2] + " at " + at); continue; }
                    clearListing(at, at.add(t.getLength() - 1));
                    createData(at, t);
                }
                if (f.length > 3 && !f[3].isEmpty()) setPlateComment(at, f[3].replaceAll("^\"|\"$", ""));
                rep.println("OK " + at + " " + full + " " + f[2]);
            }
        }
    }

    private DataType resolve(String t) {
        Matcher arr = Pattern.compile("^(.*)\\[(\\d+)\\]$").matcher(t);
        if (arr.matches()) {
            DataType el = resolve(arr.group(1));
            return el == null ? null : new ArrayDataType(el, Integer.parseInt(arr.group(2)), el.getLength());
        }
        if (t.endsWith("*")) {
            DataType to = resolve(t.substring(0, t.length() - 1));
            return new PointerDataType(to == null ? VoidDataType.dataType : to, dtm);
        }
        switch (t) {
            case "int": return IntegerDataType.dataType;
            case "uint": return UnsignedIntegerDataType.dataType;
            case "char": return CharDataType.dataType;
            case "void": return VoidDataType.dataType;
        }
        return index.get(t);
    }
}
