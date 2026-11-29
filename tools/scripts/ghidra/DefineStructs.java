// Creates/replaces structs from a text description (re\types\*.txt). Arguments: <spec.txt> <report.txt>
// Format: "struct h3::Name 0xSIZE description", followed by "0xOFFSET type name [# comment]".
// Type: built-in (int, uint, char, uchar, short, ushort, void, float, ...), h3::Type or _iobuf (looked up in /h3types.pdb
// and by name), suffixes * and [N]. The struct is placed in /h3types.pdb/<path without the last name>, the layout is explicit (no packing).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.regex.*;

public class DefineStructs extends GhidraScript {
    private DataTypeManager dtm;
    private final Map<String, DataType> index = new HashMap<>();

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
        try (PrintWriter rep = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            StructureDataType cur = null;
            for (String raw : Files.readAllLines(Paths.get(a[0]), java.nio.charset.StandardCharsets.UTF_8)) {
                String line = raw.replaceAll("\\s+#.*$", "").trim();
                if (line.isEmpty() || line.startsWith("#")) continue;
                if (line.startsWith("struct ")) {
                    if (cur != null) commit(cur, rep);
                    String[] p = line.split("\\s+", 4);
                    String full = p[1];
                    int sep = full.lastIndexOf("::");
                    String nsPath = sep < 0 ? "" : "/" + full.substring(0, sep).replace("::", "/");
                    cur = new StructureDataType(new CategoryPath("/h3types.pdb" + nsPath), full.substring(sep + 2), Integer.decode(p[2]), dtm);
                    if (p.length > 3) cur.setDescription(p[3]);
                    continue;
                }
                String[] p = line.split("\\s+", 3);
                int off = Integer.decode(p[0]);
                DataType t = resolve(p[1]);
                if (t == null) { rep.println("UNRESOLVED " + p[1] + " in " + (cur == null ? "?" : cur.getName())); t = Undefined1DataType.dataType; }
                cur.replaceAtOffset(off, t, t.getLength(), p[2], null);
                String c = raw.contains("#") ? raw.substring(raw.indexOf('#') + 1).trim() : null;
                if (c != null && !c.isEmpty()) cur.getComponentAt(off).setComment(c);
            }
            if (cur != null) commit(cur, rep);
        }
    }

    private void commit(StructureDataType s, PrintWriter rep) {
        DataType r = dtm.addDataType(s, DataTypeConflictHandler.REPLACE_HANDLER);
        // REPLACE keeps the old description of an existing type: set it explicitly.
        if (s.getDescription() != null && !s.getDescription().equals(r.getDescription())) r.setDescription(s.getDescription());
        // The created struct is available to the following descriptions of the same file (otherwise a field of its type is UNRESOLVED).
        String ns = r.getCategoryPath().getPath().substring("/h3types.pdb".length()).replaceFirst("^/", "").replace("/", "::");
        index.put((ns.isEmpty() ? "" : ns + "::") + r.getName(), r);
        rep.println("STRUCT " + r.getPathName() + " len " + r.getLength());
        println("struct " + r.getPathName() + " " + r.getLength());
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
            case "void": return VoidDataType.dataType;
            case "int": return IntegerDataType.dataType;
            case "uint": return UnsignedIntegerDataType.dataType;
            case "char": return CharDataType.dataType;
            case "uchar": return UnsignedCharDataType.dataType;
            case "short": return ShortDataType.dataType;
            case "ushort": return UnsignedShortDataType.dataType;
            case "float": return FloatDataType.dataType;
            case "double": return DoubleDataType.dataType;
        }
        return index.get(t);
    }
}
