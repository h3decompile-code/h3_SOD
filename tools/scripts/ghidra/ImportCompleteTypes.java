// Fills in the fields of incomplete H3API structs (in the PDB they were only declarations, length 1) from the ExportPdbTypes.java export.
// Arguments: <complete_types.json> <report.txt>
// A struct is changed in place (references to it are preserved) only if it is currently incomplete (length <= 1, no fields).
// Enums, unions and structs from the export that are missing in the database are created.
// Field types are looked up in the main database by path; pointers and arrays are rebuilt; a type that is not found becomes undefined of the required length.
import ghidra.program.model.data.*;
import ghidra.app.script.GhidraScript;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.regex.*;

public class ImportCompleteTypes extends GhidraScript {
    private DataTypeManager dtm;
    private PrintWriter report;
    private final Set<String> missing = new TreeSet<>();

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        dtm = currentProgram.getDataTypeManager();
        report = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"));
        List<Map<?, ?>> items = new ArrayList<>();
        for (Object o : (List<?>) new Json(new String(Files.readAllBytes(Paths.get(a[0])), "UTF-8")).parse()) items.add((Map<?, ?>) o);
        // 1. Missing types: enums are created complete right away, unions and structs empty (they are filled below).
        Set<String> created = new HashSet<>();
        for (Map<?, ?> t : items) {
            String path = (String) t.get("path"), kind = (String) t.get("kind");
            if (dtm.getDataType(path) != null) continue;
            DataTypePath dp = parsePath(path);
            DataType nt;
            if ("enum".equals(kind)) {
                EnumDataType en = new EnumDataType(dp.getCategoryPath(), dp.getDataTypeName(), ((Number) t.get("len")).intValue(), dtm);
                for (Object v : (List<?>) t.get("values")) { List<?> kv = (List<?>) v; en.add((String) kv.get(0), ((Number) kv.get(1)).longValue()); }
                nt = en;
            } else if ("union".equals(kind)) nt = new UnionDataType(dp.getCategoryPath(), dp.getDataTypeName(), dtm);
            else if ("struct".equals(kind)) nt = new StructureDataType(dp.getCategoryPath(), dp.getDataTypeName(), 0, dtm);
            else continue;
            dtm.addDataType(nt, DataTypeConflictHandler.DEFAULT_HANDLER);
            created.add(path);
            report.println("CREATED " + kind + " " + path);
        }
        // 2. Filling: unions first (structs embed them by value), then structs.
        int done = 0;
        for (String pass : new String[]{"union", "struct"}) {
            for (Map<?, ?> t : items) {
                if (!pass.equals(t.get("kind"))) continue;
                String path = (String) t.get("path");
                int len = ((Number) t.get("len")).intValue();
                DataType dt = dtm.getDataType(path);
                if (dt instanceof Union) {
                    Union u = (Union) dt;
                    if (u.getNumComponents() > 0) { report.println("SKIP (has fields) " + path); continue; }
                    for (Object co : (List<?>) t.get("comps")) {
                        Map<?, ?> c = (Map<?, ?>) co;
                        int clen = ((Number) c.get("len")).intValue();
                        DataType ft = build((Map<?, ?>) c.get("type"));
                        if (ft == null || ft.getLength() != clen) ft = new ArrayDataType(Undefined1DataType.dataType, clen, 1);
                        u.add(ft, clen, (String) c.get("name"), null);
                    }
                    report.println("OK union " + path + " len " + u.getLength() + (u.getLength() != len ? " != " + len : ""));
                    done++;
                    continue;
                }
                if (!(dt instanceof Structure)) { report.println("NOTFOUND " + path); continue; }
                Structure s = (Structure) dt;
                if (s.getLength() > 1 || s.getNumDefinedComponents() > 0) { report.println("SKIP (already complete) " + path + " len " + s.getLength()); continue; }
                s.setPackingEnabled(false);
                s.deleteAll();
                s.growStructure(len);
                for (Object co : (List<?>) t.get("comps")) {
                    Map<?, ?> c = (Map<?, ?>) co;
                    int off = ((Number) c.get("off")).intValue(), clen = ((Number) c.get("len")).intValue();
                    if (Boolean.TRUE.equals(c.get("bitfield"))) { report.println("  bitfield skipped " + path + " +" + off); continue; }
                    DataType ft = build((Map<?, ?>) c.get("type"));
                    if (ft == null || ft.getLength() != clen) ft = new ArrayDataType(Undefined1DataType.dataType, clen, 1);
                    s.replaceAtOffset(off, ft, clen, (String) c.get("name"), null);
                }
                if (s.getLength() != len) report.println("LENGTH " + path + " " + s.getLength() + " != " + len);
                report.println("OK " + (created.contains(path) ? "new " : "") + path + " len " + s.getLength() + " fields " + s.getNumDefinedComponents());
                done++;
            }
        }
        report.println("# missing field types (undefined used): " + missing);
        report.close();
        println("completed " + done + " types, missing field types: " + missing.size());
    }

    private DataType build(Map<?, ?> d) {
        if (d == null) return null;
        switch ((String) d.get("k")) {
            case "ptr": {
                Object to = d.get("to");
                DataType t = to == null ? null : build((Map<?, ?>) to);
                return new PointerDataType(t, dtm);
            }
            case "arr": {
                DataType el = build((Map<?, ?>) d.get("el"));
                int n = ((Number) d.get("n")).intValue(), elen = ((Number) d.get("elen")).intValue();
                if (el == null || el.getLength() != elen) el = new ArrayDataType(Undefined1DataType.dataType, elen, 1);
                return new ArrayDataType(el, n, elen);
            }
            default: {
                String p = (String) d.get("p");
                DataType t = dtm.getDataType(p);
                if (t == null) {
                    DataTypePath dp = parsePath(p);
                    if (dp != null) t = BuiltInDataTypeManager.getDataTypeManager().getDataType(dp);
                }
                if (t == null) { missing.add(p); return null; }
                return t;
            }
        }
    }

    private static DataTypePath parsePath(String p) {
        int i = p.lastIndexOf('/');
        if (i < 0) return null;
        return new DataTypePath(i == 0 ? CategoryPath.ROOT : new CategoryPath(p.substring(0, i)), p.substring(i + 1));
    }

    /** Minimal JSON parsing (objects, arrays, strings, numbers, true/false/null). */
    private static class Json {
        private final String s; private int i;
        Json(String s) { this.s = s; }
        Object parse() { ws(); Object v = val(); return v; }
        private void ws() { while (i < s.length() && Character.isWhitespace(s.charAt(i))) i++; }
        private Object val() {
            ws(); char c = s.charAt(i);
            if (c == '{') { i++; Map<String, Object> m = new LinkedHashMap<>(); ws(); if (s.charAt(i) == '}') { i++; return m; }
                while (true) { ws(); String k = str(); ws(); i++; m.put(k, val()); ws(); if (s.charAt(i++) == '}') return m; } }
            if (c == '[') { i++; List<Object> l = new ArrayList<>(); ws(); if (s.charAt(i) == ']') { i++; return l; }
                while (true) { l.add(val()); ws(); if (s.charAt(i++) == ']') return l; } }
            if (c == '"') return str();
            if (s.startsWith("true", i)) { i += 4; return Boolean.TRUE; }
            if (s.startsWith("false", i)) { i += 5; return Boolean.FALSE; }
            if (s.startsWith("null", i)) { i += 4; return null; }
            Matcher m = Pattern.compile("-?\\d+(\\.\\d+)?([eE][-+]?\\d+)?").matcher(s); m.find(i); i = m.end();
            return Double.parseDouble(m.group());
        }
        private String str() {
            StringBuilder b = new StringBuilder(); i++;
            while (true) { char c = s.charAt(i++);
                if (c == '"') return b.toString();
                if (c == '\\') { char e = s.charAt(i++);
                    if (e == 'u') { b.append((char) Integer.parseInt(s.substring(i, i + 4), 16)); i += 4; }
                    else b.append(e == 'n' ? '\n' : e == 't' ? '\t' : e); }
                else b.append(c); }
        }
    }
}
