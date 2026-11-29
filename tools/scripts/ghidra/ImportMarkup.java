// Restores in the current program the markup exported by ExportMarkup.java (the format is described there).
// Arguments: <export folder of one program> [force] [report.txt]; without arguments (e.g. from the GUI) it asks for the folder.
// First compares the sha256 of the file-backed memory blocks with meta.json: the markup is tied to the addresses of one
// exact exe build. On a mismatch it does nothing (force continues anyway). Order: types, functions, labels, data, comments.
// Types with the same path are replaced by the exported ones; types from external archives (windows_vs12_32 etc.) are kept
// if they already exist. Missing functions are created (disassembling from the entry point), so running the analysis
// before the import is optional. Running it again gives the same result. With -readOnly it works as a dry run.
import com.google.gson.*;
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.address.*;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.listing.Function.FunctionUpdateType;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.MessageDigest;
import java.util.*;

public class ImportMarkup extends GhidraScript {
    private final Gson gson = new GsonBuilder().disableHtmlEscaping().create();
    private final Map<String, Integer> stats = new TreeMap<>();
    private final List<String> problems = new ArrayList<>();
    private DataTypeManager dtm;
    private SymbolTable st;
    private Listing listing;
    private final Map<String, JsonObject> defs = new LinkedHashMap<>();
    private final Map<String, DataType> made = new HashMap<>();
    private final Set<String> defining = new HashSet<>(), filled = new HashSet<>(), kept = new HashSet<>();

    private void count(String k) { stats.merge(k, 1, Integer::sum); }
    private void problem(String s) { problems.add(s); count("problem"); }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        Path dir = a.length > 0 ? Paths.get(a[0]) : askDirectory("Export folder of this program (with meta.json)", "Import").toPath();
        boolean force = a.length > 1 && a[1].equals("force");
        String reportPath = a.length > 2 ? a[2] : a.length > 1 && !force ? a[1] : null;
        dtm = currentProgram.getDataTypeManager();
        st = currentProgram.getSymbolTable();
        listing = currentProgram.getListing();

        if (!checkMeta(JsonParser.parseString(Files.readString(dir.resolve("meta.json"), StandardCharsets.UTF_8)).getAsJsonObject()) && !force) {
            printerr("ImportMarkup: program memory does not match the export (see above), nothing done. Run with force if this is expected.");
            return;
        }
        for (JsonObject d : read(dir.resolve("types.jsonl"))) defs.put(d.get("path").getAsString(), d);
        importTypes();
        List<JsonObject> fns = read(dir.resolve("functions.jsonl"));
        for (JsonObject r : fns) guard("function " + r.get("entry"), () -> importFunction(r));
        for (JsonObject r : fns) if (r.has("thunk")) guard("thunk " + r.get("entry"), () -> importThunk(r));
        for (JsonObject r : read(dir.resolve("labels.jsonl"))) guard("label " + r.get("addr") + " " + r.get("name"), () -> importLabel(r));
        for (JsonObject r : read(dir.resolve("data.jsonl"))) guard("data " + r.get("addr"), () -> importData(r));
        for (JsonObject r : read(dir.resolve("comments.jsonl"))) guard("comment " + r.get("addr"), () -> importComment(r));

        if (reportPath != null) {
            try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(reportPath), StandardCharsets.UTF_8))) {
                for (String p : problems) w.println(p);
                for (Map.Entry<String, Integer> e : stats.entrySet()) w.println("# " + e.getKey() + " = " + e.getValue());
            }
        }
        for (String p : problems.subList(0, Math.min(20, problems.size()))) println("  " + p);
        println("ImportMarkup " + currentProgram.getName() + " <- " + dir + " " + stats);
    }

    interface Step { void run() throws Exception; }

    private void guard(String what, Step s) {
        try { s.run(); }
        catch (Exception e) { problem(what + ": " + e); }
    }

    private static List<JsonObject> read(Path p) throws IOException {
        List<JsonObject> l = new ArrayList<>();
        for (String line : Files.readAllLines(p, StandardCharsets.UTF_8))
            if (!line.isBlank()) l.add(JsonParser.parseString(line).getAsJsonObject());
        return l;
    }

    private Address addr(String s) { return currentProgram.getAddressFactory().getAddress(s); }
    private static String str(JsonObject o, String k) { return o.has(k) && !o.get(k).isJsonNull() ? o.get(k).getAsString() : null; }
    private static boolean flag(JsonObject o, String k) { return o.has(k) && o.get(k).getAsBoolean(); }

    // ---- build check ----

    private boolean checkMeta(JsonObject meta) throws Exception {
        boolean ok = true;
        for (JsonElement e : meta.getAsJsonArray("blocks")) {
            JsonObject b = e.getAsJsonObject();
            MemoryBlock mb = currentProgram.getMemory().getBlock(b.get("name").getAsString());
            String what = "block " + b.get("name").getAsString();
            if (mb == null || !mb.getStart().toString().equals(b.get("start").getAsString()) || mb.getSize() != b.get("size").getAsLong()) {
                printerr(what + ": missing or at another address/size"); ok = false;
            }
            else if (!sha256(mb).equals(b.get("sha256").getAsString())) { printerr(what + ": different contents (sha256)"); ok = false; }
        }
        return ok;
    }

    private static String sha256(MemoryBlock b) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        byte[] buf = new byte[65536];
        for (long off = 0; off < b.getSize(); off += buf.length) {
            int n = (int) Math.min(buf.length, b.getSize() - off);
            b.getBytes(b.getStart().add(off), buf, 0, n);
            md.update(buf, 0, n);
        }
        return HexFormat.of().formatHex(md.digest());
    }

    // ---- types ----

    private void importTypes() {
        for (String path : defs.keySet()) guard("type " + path, () -> named(path));
        for (String path : defs.keySet()) {
            String kind = defs.get(path).get("kind").getAsString();
            if (kind.equals("struct") || kind.equals("union")) guard("type " + path, () -> fillComposite(path));
        }
        for (String path : defs.keySet())
            if (defs.get(path).get("kind").getAsString().equals("funcdef")) guard("type " + path, () -> fillFuncdef(path));
    }

    private DataType resolve(JsonElement ref) throws Exception {
        if (ref == null || ref.isJsonNull()) return null;
        if (ref.isJsonPrimitive()) {
            String p = ref.getAsString();
            return p.isEmpty() ? null : named(p);
        }
        JsonObject o = ref.getAsJsonObject();
        if (o.has("ptr")) return new PointerDataType(resolve(o.get("ptr")), o.has("len") ? o.get("len").getAsInt() : -1, dtm);
        DataType el = resolve(o.get("arr"));
        return new ArrayDataType(el, o.get("n").getAsInt(), o.get("elen").getAsInt(), dtm);
    }

    private DataType named(String path) throws Exception {
        DataType dt = made.get(path);
        if (dt != null) return dt;
        JsonObject d = defs.get(path);
        if (d == null) {
            if (path.equals(DataType.DEFAULT.getPathName())) dt = DataType.DEFAULT;
            if (dt == null) dt = dtm.getDataType(path);
            if (dt == null) dt = BuiltInDataTypeManager.getDataTypeManager().getDataType(path);
            if (dt == null) { problem("no type " + path + ", using undefined instead"); dt = DataType.DEFAULT; }
            made.put(path, dt);
            return dt;
        }
        if (!defining.add(path)) throw new IllegalStateException("type cycle through " + path);
        try {
            dt = define(path, d);
        }
        finally { defining.remove(path); }
        made.put(path, dt);
        return dt;
    }

    private DataType define(String path, JsonObject d) throws Exception {
        int i = path.lastIndexOf('/');
        CategoryPath cat = new CategoryPath(i == 0 ? "/" : path.substring(0, i));
        String name = path.substring(i + 1);
        DataType existing = dtm.getDataType(cat, name);
        if (d.has("archive") && existing != null) { kept.add(path); count("type.kept"); return existing; }
        String kind = d.get("kind").getAsString();
        switch (kind) {
            case "struct", "union" -> {
                boolean struct = kind.equals("struct");
                if (existing != null && (struct ? existing instanceof Structure : existing instanceof Union)) return existing;
                boolean packed = !"off".equals(str(d, "pack"));
                DataType shell = struct ? new StructureDataType(cat, name, packed ? 0 : d.get("len").getAsInt(), dtm) : new UnionDataType(cat, name, dtm);
                count("type.created");
                return existing == null ? dtm.addDataType(shell, DataTypeConflictHandler.DEFAULT_HANDLER) : dtm.replaceDataType(existing, shell, true);
            }
            case "funcdef" -> {
                if (existing instanceof FunctionDefinition) return existing;
                count("type.created");
                DataType shell = new FunctionDefinitionDataType(cat, name, dtm);
                return existing == null ? dtm.addDataType(shell, DataTypeConflictHandler.DEFAULT_HANDLER) : dtm.replaceDataType(existing, shell, true);
            }
            case "enum" -> {
                EnumDataType e = new EnumDataType(cat, name, d.get("len").getAsInt(), dtm);
                for (JsonElement v : d.getAsJsonArray("values")) {
                    JsonObject o = v.getAsJsonObject();
                    e.add(o.get("name").getAsString(), o.get("value").getAsLong(), str(o, "comment"));
                }
                e.setDescription(str(d, "desc"));
                return put(existing, e);
            }
            case "typedef" -> {
                return put(existing, new TypedefDataType(cat, name, resolve(d.get("base")), dtm));
            }
            default -> throw new IllegalArgumentException("unknown kind " + kind);
        }
    }

    private DataType put(DataType existing, DataType nw) throws Exception {
        if (existing == null) { count("type.created"); return dtm.addDataType(nw, DataTypeConflictHandler.DEFAULT_HANDLER); }
        if (existing.isEquivalent(nw) && (nw instanceof TypeDef || Objects.equals(nz(existing.getDescription()), nz(nw.getDescription())))) return existing;
        count("type.replaced");
        return dtm.replaceDataType(existing, nw, true);
    }

    private static String nz(String s) { return s == null || s.isEmpty() ? null : s; }

    /** Types embedded by value (not through a pointer): their layout is needed first. */
    private void byValue(JsonElement ref, List<String> out) {
        if (ref == null || ref.isJsonNull()) return;
        if (ref.isJsonPrimitive()) {
            String p = ref.getAsString();
            JsonObject d = defs.get(p);
            if (d == null) return;
            String kind = d.get("kind").getAsString();
            if (kind.equals("struct") || kind.equals("union")) out.add(p);
            else if (kind.equals("typedef")) byValue(d.get("base"), out);
        }
        else if (ref.getAsJsonObject().has("arr")) byValue(ref.getAsJsonObject().get("arr"), out);
    }

    private void fillComposite(String path) throws Exception {
        if (!filled.add(path)) return;
        Composite c = (Composite) named(path);
        if (kept.contains(path)) return;  // an external archive type that already exists stays as is
        JsonObject d = defs.get(path);
        JsonArray fields = d.getAsJsonArray("fields");
        List<String> deps = new ArrayList<>();
        for (JsonElement f : fields) byValue(f.getAsJsonObject().get("type"), deps);
        for (String dep : deps) fillComposite(dep);

        String pack = str(d, "pack");
        boolean packed = !"off".equals(pack);
        if (c instanceof Structure s) s.deleteAll();
        else {
            Set<Integer> all = new HashSet<>();
            for (int i = 0; i < c.getNumComponents(); i++) all.add(i);
            c.delete(all);
        }
        if (!packed) c.setPackingEnabled(false);
        else if (pack == null) { c.setPackingEnabled(true); c.setToDefaultPacking(); }
        else c.setExplicitPackingValue(Integer.parseInt(pack));
        int len = d.get("len").getAsInt();
        if (c instanceof Structure s && !packed) s.setLength(len);

        for (JsonElement fe : fields) {
            JsonObject f = fe.getAsJsonObject();
            DataType t = resolve(f.get("type"));
            String name = str(f, "name"), comment = str(f, "comment");
            int flen = f.get("len").getAsInt();
            if (f.has("bits")) {
                int bits = f.get("bits").getAsInt();
                if (c instanceof Structure s && !packed) s.insertBitFieldAt(f.get("off").getAsInt(), flen, f.get("bitoff").getAsInt(), t, bits, name, comment);
                else c.addBitField(t, bits, name, comment);
            }
            else if (c instanceof Structure s && !packed) {
                if (flen == 0) s.insertAtOffset(f.get("off").getAsInt(), t, 0, name, comment);
                else s.replaceAtOffset(f.get("off").getAsInt(), t, flen, name, comment);
            }
            else c.add(t, flen, name, comment);
        }
        String align = str(d, "align");
        if (align == null) c.setToDefaultAligned();
        else if (align.equals("machine")) c.setToMachineAligned();
        else c.setExplicitMinimumAlignment(Integer.parseInt(align));
        c.setDescription(str(d, "desc"));
        int got = c.isZeroLength() ? 0 : c.getLength();
        if (got != len) problem("type " + path + ": length " + got + " instead of " + len);
        count("type.filled");
    }

    private void fillFuncdef(String path) throws Exception {
        JsonObject d = defs.get(path);
        DataType dt = named(path);
        if (kept.contains(path) || !(dt instanceof FunctionDefinition f)) return;
        f.setReturnType(resolve(d.get("ret")));
        List<ParameterDefinition> args = new ArrayList<>();
        for (JsonElement e : d.getAsJsonArray("args")) {
            JsonObject o = e.getAsJsonObject();
            args.add(new ParameterDefinitionImpl(str(o, "name"), resolve(o.get("type")), str(o, "comment")));
        }
        f.setArguments(args.toArray(new ParameterDefinition[0]));
        f.setCallingConvention(str(d, "cc"));
        f.setVarArgs(flag(d, "varargs"));
        f.setNoReturn(flag(d, "noreturn"));
        f.setDescription(str(d, "desc"));
        count("type.filled");
    }

    // ---- names ----

    private Namespace namespace(JsonElement list, SourceType src) throws Exception {
        Namespace cur = currentProgram.getGlobalNamespace();
        if (list == null || list.isJsonNull()) return cur;
        for (JsonElement e : list.getAsJsonArray()) {
            JsonObject o = e.getAsJsonObject();
            String n = o.get("n").getAsString();
            if (o.has("fn")) {
                Function f = getFunctionAt(addr(o.get("fn").getAsString()));
                if (f == null) throw new IllegalStateException("no function namespace " + n + " @ " + o.get("fn"));
                cur = f;
                continue;
            }
            Namespace nx = null;
            for (Symbol s : st.getSymbols(n, cur))
                if (s.getSymbolType() == SymbolType.NAMESPACE || s.getSymbolType() == SymbolType.CLASS) { nx = (Namespace) s.getObject(); break; }
            if (nx == null) nx = flag(o, "class") ? st.createClass(cur, n, src) : st.createNameSpace(cur, n, src);
            else if (flag(o, "class") && !(nx instanceof GhidraClass)) nx = NamespaceUtils.convertNamespaceToClass(nx);
            cur = nx;
        }
        return cur;
    }

    private void importFunction(JsonObject r) throws Exception {
        Address ep = addr(r.get("entry").getAsString());
        Function f = getFunctionAt(ep);
        if (f == null) {
            if (listing.getInstructionAt(ep) == null) disassemble(ep);
            f = createFunction(ep, null);
            if (f == null) { problem("function " + ep + ": could not create"); return; }
            count("fn.created");
        }
        // Ghidra may turn a new function that is a single jump into a thunk; the export says what it should be.
        if (!r.has("thunk") && f.isThunk()) { f.setThunkedFunction(null); count("fn.unthunked"); }
        if (r.has("name") && !f.isThunk()) {
            SourceType src = SourceType.valueOf(r.get("src").getAsString());
            Namespace ns = namespace(r.get("ns"), src);
            String name = r.get("name").getAsString();
            Symbol s = f.getSymbol();
            if (!s.getName().equals(name) || !s.getParentNamespace().equals(ns)) { s.setNameAndNamespace(name, ns, src); count("fn.named"); }
            else if (s.getSource() != src) s.setSource(src);
        }
        if (r.has("sigsrc")) { applySignature(f, r); count("fn.signature"); }
    }

    private void applySignature(Function f, JsonObject r) throws Exception {
        SourceType src = SourceType.valueOf(r.get("sigsrc").getAsString());
        DataType ret = resolve(r.get("ret"));
        boolean custom = flag(r, "custom");
        List<Parameter> params = new ArrayList<>();
        for (JsonElement e : r.getAsJsonArray("params")) {
            JsonObject p = e.getAsJsonObject();
            DataType t = resolve(p.get("type"));
            String name = p.get("name").getAsString();
            params.add(custom ? new ParameterImpl(name, t, VariableStorage.deserialize(currentProgram, p.get("st").getAsString()), currentProgram)
                : new ParameterImpl(name, t, currentProgram));
        }
        ReturnParameterImpl rv = custom ? new ReturnParameterImpl(ret, VariableStorage.deserialize(currentProgram, r.get("retst").getAsString()), currentProgram)
            : new ReturnParameterImpl(ret, currentProgram);
        f.updateFunction(str(r, "cc"), rv, params,
            custom ? FunctionUpdateType.CUSTOM_STORAGE : FunctionUpdateType.DYNAMIC_STORAGE_FORMAL_PARAMS, true, src);
        f.setVarArgs(flag(r, "varargs"));
        f.setNoReturn(flag(r, "noreturn"));
        f.setInline(flag(r, "inline"));
    }

    private void importThunk(JsonObject r) {
        String t = r.get("thunk").getAsString();
        Function f = getFunctionAt(addr(r.get("entry").getAsString()));
        if (f == null || f.isThunk() || t.isEmpty() || t.equals("external")) return;
        Function target = getFunctionAt(addr(t));
        if (target == null) { problem("thunk " + f.getEntryPoint() + ": no function at " + t); return; }
        f.setThunkedFunction(target);
        count("fn.thunk");
    }

    private void importLabel(JsonObject r) throws Exception {
        Address ad = addr(r.get("addr").getAsString());
        SourceType src = SourceType.valueOf(r.get("src").getAsString());
        Namespace ns = namespace(r.get("ns"), src);
        String name = r.get("name").getAsString();
        Symbol s = st.getSymbol(name, ad, ns);
        if (s == null) { s = st.createLabel(ad, name, ns, src); count("label.created"); }
        else if (s.getSource() != src) s.setSource(src);
        if (flag(r, "primary") && !s.isPrimary()) s.setPrimary();
    }

    // ---- data and comments ----

    private Object ref(DataType dt) {  // same encoding as ExportMarkup.ref
        if (dt == null) return "";
        if (dt instanceof Pointer p) {
            Map<String, Object> m = new LinkedHashMap<>();
            m.put("ptr", ref(p.getDataType()));
            if (!p.hasLanguageDependantLength()) m.put("len", p.getLength());
            return m;
        }
        if (dt instanceof Array arr) {
            Map<String, Object> m = new LinkedHashMap<>();
            m.put("arr", ref(arr.getDataType()));
            m.put("n", arr.getNumElements());
            m.put("elen", arr.getElementLength());
            return m;
        }
        return dt.getPathName();
    }

    private void importData(JsonObject r) throws Exception {
        Address ad = addr(r.get("addr").getAsString());
        int len = r.get("len").getAsInt();
        Data cur = listing.getDefinedDataAt(ad);
        if (cur != null && cur.getLength() == len && gson.toJson(ref(cur.getDataType())).equals(gson.toJson(r.get("type")))) return;
        DataUtilities.createData(currentProgram, ad, resolve(r.get("type")), len, DataUtilities.ClearDataMode.CLEAR_ALL_CONFLICT_DATA);
        count("data.created");
    }

    private void importComment(JsonObject r) {
        Address ad = addr(r.get("addr").getAsString());
        CommentType t = CommentType.valueOf(r.get("kind").getAsString());
        String text = r.get("text").getAsString();
        if (!text.equals(listing.getComment(t, ad))) { listing.setComment(ad, t, text); count("comment.set"); }
    }
}
