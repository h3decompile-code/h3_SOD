// Exports the markup of a program from a Ghidra database to text, so it can be restored in another database (ImportMarkup.java).
// Arguments: <folder> [subfolder]; without arguments (e.g. from the GUI) it asks for the folder.
// Writes to <folder>/<subfolder, or the program name without .exe>/:
//   meta.json       - program, file sha256, image base, language, sha256 of every memory block loaded from the file;
//   types.jsonl     - data types except built-in and derived ones (pointers and arrays are described where they are used);
//   functions.jsonl - all functions: entry point, name and namespace, signature (when it is not the default one);
//   labels.jsonl    - labels with source IMPORTED or USER_DEFINED (analysis labels such as switch/case are recreated by Ghidra);
//   data.jsonl      - defined data that has our name or a type from its own category (not the root /, /PE, /DOS);
//   comments.jsonl  - all comments except the PE loader's resource dumps (PLATE "Rsrc_..."): they quote the game's own
//                     resources (menus, dialogs) and the loader recreates them when the exe is imported;
//   symbols.csv     - a flat list of names (address, kind, full name) for other tools.
// A type reference is a path (/h3types.pdb/h3/H3Hero, /int) or an object: {"ptr": ref, "len": n} ("len" only for pointers
// of non-default size, "" is a pointer without a type), {"arr": ref, "n": count, "elen": element length}.
// Lines are sorted and there is no export timestamp: exporting an unchanged program gives the same text.
import com.google.gson.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.MessageDigest;
import java.util.*;

public class ExportMarkup extends GhidraScript {
    private final Gson gson = new GsonBuilder().disableHtmlEscaping().create();
    private final Map<String, Integer> stats = new TreeMap<>();

    private void count(String k) { stats.merge(k, 1, Integer::sum); }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        String root = a.length > 0 ? a[0] : askDirectory("Folder to export the markup to", "Export").getPath();
        String sub = a.length > 1 ? a[1] : currentProgram.getName().replaceFirst("(?i)\\.exe$", "");
        Path dir = Paths.get(root, sub);
        Files.createDirectories(dir);
        write(dir.resolve("types.jsonl"), types());
        write(dir.resolve("functions.jsonl"), functions());
        List<Symbol> labels = labels();
        write(dir.resolve("labels.jsonl"), labelLines(labels));
        write(dir.resolve("data.jsonl"), data());
        write(dir.resolve("comments.jsonl"), comments());
        write(dir.resolve("symbols.csv"), symbolsCsv(labels));
        write(dir.resolve("meta.json"), List.of(new GsonBuilder().disableHtmlEscaping().setPrettyPrinting().create().toJson(meta())));
        println("ExportMarkup " + currentProgram.getName() + " -> " + dir + " " + stats);
    }

    private void write(Path p, List<String> lines) throws IOException {
        try (Writer w = new OutputStreamWriter(new FileOutputStream(p.toFile()), StandardCharsets.UTF_8)) {
            for (String l : lines) w.write(l + "\n");
        }
    }

    // ---- type references ----

    private Object ref(DataType dt) {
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

    private static Map<String, Object> obj(Object... kv) {
        Map<String, Object> m = new LinkedHashMap<>();
        for (int i = 0; i < kv.length; i += 2) if (kv[i + 1] != null) m.put((String) kv[i], kv[i + 1]);
        return m;
    }

    private static String nz(String s) { return s == null || s.isEmpty() ? null : s; }

    // ---- types ----

    private List<String> types() {
        DataTypeManager dtm = currentProgram.getDataTypeManager();
        TreeMap<String, String> out = new TreeMap<>();
        Iterator<DataType> it = dtm.getAllDataTypes();
        while (it.hasNext()) {
            DataType dt = it.next();
            if (dt instanceof BuiltInDataType || dt instanceof Pointer || dt instanceof Array || dt instanceof BitFieldDataType) continue;
            Map<String, Object> m = obj("path", dt.getPathName());
            SourceArchive sa = dt.getSourceArchive();
            if (sa != null && sa.getArchiveType() != ArchiveType.PROGRAM) m.put("archive", sa.getName());
            if (dt instanceof Composite c) {
                m.put("kind", c instanceof Union ? "union" : "struct");
                m.put("len", c.isZeroLength() ? 0 : c.getLength());
                if (!c.isPackingEnabled()) m.put("pack", "off");
                else if (!c.hasDefaultPacking()) m.put("pack", c.getExplicitPackingValue());
                if (c.isMachineAligned()) m.put("align", "machine");
                else if (c.hasExplicitMinimumAlignment()) m.put("align", c.getExplicitMinimumAlignment());
                List<Object> fields = new ArrayList<>();
                for (DataTypeComponent comp : c.getDefinedComponents()) {
                    Map<String, Object> f = obj("off", c instanceof Union ? null : comp.getOffset(), "len", comp.getLength(),
                        "name", nz(comp.getFieldName()));
                    if (comp.isBitFieldComponent()) {
                        BitFieldDataType bf = (BitFieldDataType) comp.getDataType();
                        f.put("type", ref(bf.getBaseDataType()));
                        f.put("bits", bf.getDeclaredBitSize());
                        f.put("bitoff", bf.getBitOffset());
                    }
                    else f.put("type", ref(comp.getDataType()));
                    if (nz(comp.getComment()) != null) f.put("comment", comp.getComment());
                    fields.add(f);
                }
                m.put("fields", fields);
                count("type." + m.get("kind"));
            }
            else if (dt instanceof ghidra.program.model.data.Enum e) {
                m.put("kind", "enum");
                m.put("len", e.getLength());
                List<Object> values = new ArrayList<>();
                for (String n : e.getNames()) values.add(obj("name", n, "value", e.getValue(n), "comment", nz(e.getComment(n))));
                m.put("values", values);
                count("type.enum");
            }
            else if (dt instanceof TypeDef td) {
                m.put("kind", "typedef");
                m.put("base", ref(td.getDataType()));
                count("type.typedef");
            }
            else if (dt instanceof FunctionDefinition fd) {
                m.put("kind", "funcdef");
                m.put("ret", ref(fd.getReturnType()));
                List<Object> args = new ArrayList<>();
                for (ParameterDefinition p : fd.getArguments())
                    args.add(obj("name", nz(p.getName()), "type", ref(p.getDataType()), "comment", nz(p.getComment())));
                m.put("args", args);
                m.put("cc", fd.getCallingConventionName());
                if (fd.hasVarArgs()) m.put("varargs", true);
                if (fd.hasNoReturn()) m.put("noreturn", true);
                count("type.funcdef");
            }
            else { count("type.skipped." + dt.getClass().getSimpleName()); continue; }
            // A typedef's description is its base type's description and cannot be set, so it is not exported.
            if (!(dt instanceof TypeDef) && nz(dt.getDescription()) != null) m.put("desc", dt.getDescription());
            out.put(dt.getPathName(), gson.toJson(m));
        }
        return new ArrayList<>(out.values());
    }

    // ---- functions, labels, data, comments ----

    private List<Object> ns(Namespace n) {
        LinkedList<Object> l = new LinkedList<>();
        for (; n != null && !n.isGlobal(); n = n.getParentNamespace())
            l.addFirst(n instanceof GhidraClass ? obj("n", n.getName(), "class", true)
                : n instanceof Function f ? obj("n", n.getName(), "fn", f.getEntryPoint().toString()) : obj("n", n.getName()));
        return l.isEmpty() ? null : l;
    }

    private List<String> functions() {
        List<String> out = new ArrayList<>();
        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
            Map<String, Object> m = obj("entry", f.getEntryPoint().toString());
            Symbol s = f.getSymbol();
            if (f.isThunk()) {
                Function t = f.getThunkedFunction(false);
                m.put("thunk", t == null ? "" : t.isExternal() ? "external" : t.getEntryPoint().toString());
            }
            else if (s.getSource() != SourceType.DEFAULT) {
                m.put("name", f.getName());
                m.put("src", s.getSource().name());
                m.put("ns", ns(f.getParentNamespace()));
            }
            if (!f.isThunk() && f.getSignatureSource() != SourceType.DEFAULT) {
                m.put("sigsrc", f.getSignatureSource().name());
                m.put("cc", f.getCallingConventionName());
                m.put("ret", ref(f.getReturnType()));
                boolean custom = f.hasCustomVariableStorage();
                if (custom) {
                    m.put("custom", true);
                    m.put("retst", f.getReturn().getVariableStorage().getSerializationString());
                }
                List<Object> params = new ArrayList<>();
                for (Parameter p : f.getParameters()) {
                    if (!custom && p.isAutoParameter()) continue;
                    params.add(obj("name", p.getName(), "type", ref(p.getDataType()),
                        "st", custom ? p.getVariableStorage().getSerializationString() : null));
                }
                m.put("params", params);
                if (f.hasVarArgs()) m.put("varargs", true);
                if (f.hasNoReturn()) m.put("noreturn", true);
                if (f.isInline()) m.put("inline", true);
                count("fn.signature");
            }
            count("fn");
            out.add(gson.toJson(m));
        }
        return out;
    }

    private List<Symbol> labels() {
        List<Symbol> l = new ArrayList<>();
        SymbolIterator it = currentProgram.getSymbolTable().getAllSymbols(false);
        while (it.hasNext()) {
            Symbol s = it.next();
            if (s.getSymbolType() != SymbolType.LABEL || s.isExternal()) continue;
            if (s.getSource() != SourceType.IMPORTED && s.getSource() != SourceType.USER_DEFINED) continue;
            l.add(s);
        }
        l.sort(Comparator.comparing(Symbol::getAddress).thenComparing(s -> !s.isPrimary()).thenComparing(s -> s.getName(true)));
        return l;
    }

    private List<String> labelLines(List<Symbol> labels) {
        List<String> out = new ArrayList<>();
        for (Symbol s : labels) {
            out.add(gson.toJson(obj("addr", s.getAddress().toString(), "name", s.getName(), "ns", ns(s.getParentNamespace()),
                "src", s.getSource().name(), "primary", s.isPrimary() ? true : null)));
            count("label");
        }
        return out;
    }

    private List<String> data() {
        List<String> out = new ArrayList<>();
        SymbolTable st = currentProgram.getSymbolTable();
        DataIterator it = currentProgram.getListing().getDefinedData(true);
        while (it.hasNext()) {
            Data d = it.next();
            Symbol s = st.getPrimarySymbol(d.getAddress());
            boolean named = s != null && (s.getSource() == SourceType.IMPORTED || s.getSource() == SourceType.USER_DEFINED);
            DataType base = d.getDataType();
            while (base instanceof Pointer || base instanceof Array) base = base instanceof Pointer p ? p.getDataType() : ((Array) base).getDataType();
            // A type is "ours" when it lives in its own category: the root / (built-ins, EH/RTTI structures from analysis),
            // /PE and /DOS (loader) are filled in by Ghidra itself.
            String root = base == null ? "/" : base.getCategoryPath().getPath().replaceFirst("^(/[^/]*).*$", "$1");
            boolean ours = !root.equals("/") && !root.equals("/PE") && !root.equals("/DOS");
            if (!named && !ours) continue;
            out.add(gson.toJson(obj("addr", d.getAddress().toString(), "type", ref(d.getDataType()), "len", d.getLength())));
            count("data");
        }
        return out;
    }

    private List<String> comments() {
        Listing l = currentProgram.getListing();
        TreeMap<Address, List<String>> byAddr = new TreeMap<>();
        for (CommentType t : CommentType.values()) {
            AddressIterator it = l.getCommentAddressIterator(t, currentProgram.getMemory(), true);
            while (it.hasNext()) {
                Address ad = it.next();
                String text = l.getComment(t, ad);
                if (t == CommentType.PLATE && text.startsWith("Rsrc_")) { count("comment.skipped.rsrc"); continue; }
                byAddr.computeIfAbsent(ad, x -> new ArrayList<>())
                    .add(gson.toJson(obj("addr", ad.toString(), "kind", t.name(), "text", text)));
                count("comment");
            }
        }
        List<String> out = new ArrayList<>();
        for (List<String> v : byAddr.values()) out.addAll(v);  // within one address: in CommentType order
        return out;
    }

    private static String csv(String s) {
        return s.contains(",") || s.contains("\"") || s.contains("\n") ? "\"" + s.replace("\"", "\"\"") + "\"" : s;
    }

    private List<String> symbolsCsv(List<Symbol> labels) {
        TreeMap<Address, List<String>> rows = new TreeMap<>();
        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
            SourceType src = f.getSymbol().getSource();
            if (f.isThunk() || (src != SourceType.IMPORTED && src != SourceType.USER_DEFINED)) continue;
            rows.computeIfAbsent(f.getEntryPoint(), x -> new ArrayList<>()).add(f.getEntryPoint() + ",function," + csv(f.getSymbol().getName(true)));
        }
        for (Symbol s : labels)
            rows.computeIfAbsent(s.getAddress(), x -> new ArrayList<>()).add(s.getAddress() + "," + (s.isPrimary() ? "label" : "alias") + "," + csv(s.getName(true)));
        List<String> out = new ArrayList<>(List.of("address,kind,name"));
        for (List<String> v : rows.values()) out.addAll(v);
        return out;
    }

    // ---- meta ----

    private Map<String, Object> meta() throws Exception {
        List<Object> blocks = new ArrayList<>();
        for (MemoryBlock b : currentProgram.getMemory().getBlocks()) {
            if (!b.isInitialized() || b.getSourceInfos().stream().noneMatch(si -> si.getFileBytes().isPresent())) continue;
            blocks.add(obj("name", b.getName(), "start", b.getStart().toString(), "size", b.getSize(), "sha256", sha256(b)));
        }
        return obj("program", currentProgram.getName(), "exe_sha256", currentProgram.getExecutableSHA256(),
            "image_base", currentProgram.getImageBase().toString(), "language", currentProgram.getLanguageID().getIdAsString(),
            "compiler", currentProgram.getCompilerSpec().getCompilerSpecID().getIdAsString(), "blocks", blocks, "counts", stats);
    }

    static String sha256(MemoryBlock b) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        byte[] buf = new byte[65536];
        for (long off = 0; off < b.getSize(); off += buf.length) {
            int n = (int) Math.min(buf.length, b.getSize() - off);
            b.getBytes(b.getStart().add(off), buf, 0, n);
            md.update(buf, 0, n);
        }
        return HexFormat.of().formatHex(md.digest());
    }
}
