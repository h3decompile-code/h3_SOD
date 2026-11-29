// Inheritance and virtual tables of H3API classes (data from h3api_vtables.py: MSVC layouts + signature probe).
// Arguments: <class_bases.csv> <vtables_game.csv> <vtable_addrs.csv> <report.txt>
//  A. A class base that the PDB import (MEMBERS_ONLY) left as "_padding_" fields is replaced with the base's fields at its offset.
//  B. For polymorphic classes, FunctionDefinitions (__thiscall, this = the declaring class) and the struct
//     /h3types.pdb/h3vtbl/<Class>_vtbl are created; the field at offset 0 becomes "vftable" (a pointer to it).
//  C. vftables at the RUS addresses are typed with this struct. A function in a slot gets the name <Owner>::<method>, where Owner is
//     the most basic of the classes in whose vftables it sits in that slot (if there is exactly one), and a signature checked against RET n.
//     Manual names/signatures (USER_DEFINED) and already imported names are not touched.
// With -readOnly it works as a dry run.
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.listing.Function.FunctionUpdateType;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class ApplyH3ApiVtables extends GhidraScript {
    private final Map<String, DataType> index = new HashMap<>();
    private final Map<String, Integer> stats = new TreeMap<>();
    private final Set<String> unresolved = new TreeSet<>();
    private PrintWriter report;
    private DataTypeManager dtm;
    private static final CategoryPath VCAT = new CategoryPath("/h3types.pdb/h3vtbl");

    private void count(String k) { stats.merge(k, 1, Integer::sum); }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        dtm = currentProgram.getDataTypeManager();
        report = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[3]), "UTF-8"));
        buildIndex();
        List<Map<String, String>> bases = readCsv(a[0]), slots = readCsv(a[1]), addrs = readCsv(a[2]);

        // Ancestors (for choosing the function owner in phase C).
        Map<String, Set<String>> parents = new HashMap<>();
        for (Map<String, String> b : bases) parents.computeIfAbsent(b.get("class"), k -> new LinkedHashSet<>()).add(b.get("base"));

        Map<String, Integer> lengths = new HashMap<>();
        for (DataType dt : index.values()) if (dt instanceof Composite) lengths.put(dt.getPathName(), dt.getLength());

        phaseA(bases);
        Map<String, Structure> vtbl = phaseB(slots);
        phaseC(slots, addrs, vtbl, parents);

        // The lengths of H3API structs must not change (the layouts are checked against MSVC).
        for (DataType dt : index.values()) {
            Integer was = lengths.get(dt.getPathName());
            if (was != null && was != dt.getLength()) { report.println("LENGTH-CHANGED " + dt.getPathName() + " " + was + " -> " + dt.getLength()); count("LENGTH_CHANGED"); }
        }

        report.println("# unresolved types: " + unresolved);
        for (Map.Entry<String, Integer> e : stats.entrySet()) report.println("# " + e.getKey() + " = " + e.getValue());
        report.close();
        println("stats: " + stats);
    }

    // ---------- A: base classes ----------
    private void phaseA(List<Map<String, String>> bases) {
        Map<String, List<Map<String, String>>> byClass = new LinkedHashMap<>();
        for (Map<String, String> b : bases) byClass.computeIfAbsent(b.get("class"), k -> new ArrayList<>()).add(b);
        Set<String> done = new HashSet<>();
        for (String c : byClass.keySet()) flatten(c, byClass, done);
    }

    private void flatten(String c, Map<String, List<Map<String, String>>> byClass, Set<String> done) {
        if (!done.add(c) || !byClass.containsKey(c)) return;
        for (Map<String, String> b : byClass.get(c)) {
            flatten(b.get("base"), byClass, done);  // the base comes before the derived class
            try { flattenOne(c, b); }
            catch (Exception ex) { report.println("A-FAIL " + c + " <- " + b.get("base") + ": " + ex.getMessage()); count("A_fail"); }
        }
    }

    private void flattenOne(String c, Map<String, String> b) {
        {
            DataType sc = lookup(c), sb = lookup(b.get("base"));
            int off = Integer.parseInt(b.get("offset")), bsize = Integer.parseInt(b.get("base_size"));
            if (!(sc instanceof Structure) || !(sb instanceof Structure)) { report.println("A-NOTYPE " + c + " : " + b.get("base")); count("A_notype"); return; }
            Structure s = (Structure) sc, base = (Structure) sb;
            if (base.getNumDefinedComponents() == 0 || off + bsize > s.getLength()) {
                report.println("A-EMPTY " + c + " <- " + b.get("base") + " @" + off + " base comps " + base.getNumDefinedComponents() + " " + base.getPathName());
                count("A_empty_base"); return;
            }
            if (s.getLength() != Integer.parseInt(b.get("class_size")) || base.getLength() != bsize) {
                report.println("A-SIZE " + c + " " + s.getLength() + "/" + b.get("class_size") + " base " + base.getLength() + "/" + bsize); count("A_size_mismatch"); return;
            }
            boolean onlyPadding = true, any = false;
            for (DataTypeComponent comp : s.getDefinedComponents()) {
                if (comp.getOffset() < off || comp.getOffset() >= off + bsize) continue;
                any = true;
                if (!"_padding_".equals(comp.getFieldName())) { onlyPadding = false; break; }
            }
            if (!onlyPadding) { count("A_already_has_fields"); return; }
            explicitLayout(s);
            for (int o = off; o < off + bsize; o++) s.clearAtOffset(o);
            if (s.getLength() != Integer.parseInt(b.get("class_size"))) throw new IllegalStateException("length changed while clearing");
            for (DataTypeComponent comp : base.getDefinedComponents()) {
                if (comp.isBitFieldComponent()) continue;
                s.replaceAtOffset(off + comp.getOffset(), comp.getDataType(), comp.getLength(), comp.getFieldName(), comp.getComment());
            }
            report.println("A-OK " + c + " <- " + b.get("base") + " @" + off + (any ? "" : " (region was undefined)"));
            count("A_flattened");
        }
    }

    // ---------- B: vftable types ----------
    private Map<String, Structure> phaseB(List<Map<String, String>> slots) {
        Map<String, List<Map<String, String>>> byClass = new TreeMap<>();
        for (Map<String, String> r : slots) byClass.computeIfAbsent(r.get("class"), k -> new ArrayList<>()).add(r);
        Map<String, Structure> out = new HashMap<>();
        for (Map.Entry<String, List<Map<String, String>>> e : byClass.entrySet()) {
            try { phaseBOne(e.getKey(), e.getValue(), out); }
            catch (Exception ex) { report.println("B-FAIL " + e.getKey() + ": " + ex.getMessage()); count("B_fail"); }
        }
        return out;
    }

    private void phaseBOne(String c, List<Map<String, String>> rows, Map<String, Structure> out) {
        {
            DataType sc = lookup(c);
            if (!(sc instanceof Structure)) { report.println("B-NOTYPE " + c); count("B_notype"); return; }
            StructureDataType vt = new StructureDataType(VCAT, simple(c) + "_vtbl", 0, dtm);
            rows.sort(Comparator.comparingInt(r -> Integer.parseInt(r.get("slot"))));
            for (Map<String, String> r : rows) {
                FunctionDefinition fd = funcDef(r);
                vt.add(fd == null ? new PointerDataType(VoidDataType.dataType) : new PointerDataType(fd), 4, r.get("method"),
                    simple(r.get("decl")) + "::" + r.get("method"));
            }
            Structure vtr = (Structure) dtm.addDataType(vt, DataTypeConflictHandler.REPLACE_HANDLER);
            out.put(c, vtr);
            Structure s = (Structure) sc;
            if (s.getLength() < 4) { report.println("B-SHORT " + c + " length " + s.getLength()); count("B_short_struct"); return; }
            DataTypeComponent c0 = s.getComponentAt(0);
            String n0 = c0 == null ? null : c0.getFieldName();
            if (c0 == null || n0 == null || n0.equals("_padding_") || n0.equals("vftable")) {
                int len = s.getLength();
                explicitLayout(s);
                c0 = s.getComponentAt(0);
                if (c0 != null && c0.getLength() == 4) s.replace(c0.getOrdinal(), new PointerDataType(vtr), 4, "vftable", null);
                else s.replaceAtOffset(0, new PointerDataType(vtr), 4, "vftable", null);
                if (s.getLength() != len) throw new IllegalStateException(c + ": length changed " + len + " -> " + s.getLength());
                count("B_vftable_field");
            } else { report.println("B-FIELD0 " + c + " has '" + n0 + "' at +0, left as is"); count("B_field0_kept"); }
        }
    }

    /** A packed struct collapses when a field is cleared and shifts the following fields. Disabling packing
     *  keeps the current offsets and makes the layout explicit; after that, edits are made in place. */
    private void explicitLayout(Structure s) {
        if (s.isPackingEnabled()) {
            int len = s.getLength();
            s.setPackingEnabled(false);
            if (s.getLength() != len) throw new IllegalStateException(s.getName() + ": length changed on unpack " + len + " -> " + s.getLength());
            count("unpacked");
        }
    }

    private FunctionDefinition funcDef(Map<String, String> r) {
        if (r.get("ret").isEmpty()) { count("B_no_signature"); return null; }
        String decl = r.get("decl");
        DataType self = lookup(decl);
        DataType ret = resolve(r.get("ret"));
        List<ParameterDefinition> ps = new ArrayList<>();
        ps.add(new ParameterDefinitionImpl("this", new PointerDataType(self == null ? VoidDataType.dataType : self), null));
        String[] args = r.get("args").isEmpty() ? new String[0] : r.get("args").split("; ");
        for (int i = 0; i < args.length; i++) {
            DataType t = resolve(args[i]);
            if (t == null) { count("B_unresolved_arg"); t = Undefined4DataType.dataType; }
            ps.add(new ParameterDefinitionImpl("a" + (i + 1), t, null));
        }
        FunctionDefinitionDataType fd = new FunctionDefinitionDataType(new CategoryPath(VCAT, simple(decl)), r.get("method"), dtm);
        fd.setReturnType(ret == null ? Undefined4DataType.dataType : ret);
        fd.setArguments(ps.toArray(new ParameterDefinition[0]));
        try { fd.setCallingConvention("__thiscall"); } catch (Exception ex) { count("B_conv_fail"); }
        return (FunctionDefinition) dtm.addDataType(fd, DataTypeConflictHandler.REPLACE_HANDLER);
    }

    // ---------- C: vftables in the RUS exe ----------
    private void phaseC(List<Map<String, String>> slots, List<Map<String, String>> addrs, Map<String, Structure> vtbl,
                        Map<String, Set<String>> parents) throws Exception {
        Map<String, Map<Integer, Map<String, String>>> slotRow = new HashMap<>();
        for (Map<String, String> r : slots) slotRow.computeIfAbsent(r.get("class"), k -> new HashMap<>()).put(Integer.parseInt(r.get("slot")), r);
        // function address -> list of (class, slot)
        Map<Address, List<String[]>> occ = new TreeMap<>();
        for (Map<String, String> v : addrs) {
            String c = v.get("class");
            // vftable address in the program being marked up: the address column (any build) or rus_address (old format)
            String col = v.containsKey("address") ? "address" : "rus_address";
            Address at = toAddr(Long.parseLong(v.get(col).substring(2), 16));
            int typed = Integer.parseInt(v.get("typed_slots")), h3 = Integer.parseInt(v.get("h3api_slots"));
            Structure vt = vtbl.get(c);
            if (vt != null && typed == h3) {
                clearListing(at, at.add(4L * typed - 1));
                createData(at, vt);
                count("C_vtable_typed");
            } else {
                // The table in the exe is shorter than declared in H3API: mark up only the real slots with a pointer array
                // (and remove the vtbl struct markup if it is left over from a previous run and spills into the neighboring table).
                Data old = getDataAt(at);
                if (old != null && old.getDataType().getCategoryPath().equals(VCAT)) clearListing(at, at.add(old.getLength() - 1));
                if (typed > 0) { clearListing(at, at.add(4L * typed - 1)); createData(at, new ArrayDataType(PointerDataType.dataType, typed, 4)); }
                report.println("C-PARTIAL " + c + " typed " + typed + " of " + h3 + " slots (pointer array)"); count("C_vtable_partial");
            }
            for (int i = 0; i < typed; i++) {
                Address fa = toAddr(getInt(at.add(4L * i)) & 0xffffffffL);
                occ.computeIfAbsent(fa, k -> new ArrayList<>()).add(new String[]{c, String.valueOf(i)});
            }
        }
        for (Map.Entry<Address, List<String[]>> e : occ.entrySet()) {
            Address fa = e.getKey();
            List<String[]> list = e.getValue();
            Function fn = getFunctionAt(fa);
            if (fn == null) {
                disassemble(fa);
                fn = createFunction(fa, null);
                if (fn == null) { report.println("C-NOFUNC " + fa); count("C_nofunc"); continue; }
                count("C_func_created");
            }
            // One method per address? (different slots/names mean a shared stub, e.g. nullsub)
            Set<String> methods = new TreeSet<>();
            Set<String> classes = new TreeSet<>();
            for (String[] o : list) { methods.add(slotRow.get(o[0]).get(Integer.parseInt(o[1])).get("method")); classes.add(o[0]); }
            StringBuilder where = new StringBuilder();
            for (String[] o : list) where.append(' ').append(simple(o[0])).append('[').append(o[1]).append(']');
            String owner = null;
            if (methods.size() == 1) {
                for (String cand : classes) {
                    boolean ok = true;
                    for (String other : classes) if (!other.equals(cand) && !ancestors(other, parents).contains(cand)) { ok = false; break; }
                    if (ok) { owner = cand; break; }
                }
            }
            if (owner == null) {
                appendPlate(fn, "H3API vtable slot (ambiguous owner):" + where);
                report.println("C-AMBIG " + fa + " " + methods + where); count("C_ambiguous");
                continue;
            }
            String[] first = null;
            for (String[] o : list) if (o[0].equals(owner)) first = o;
            Map<String, String> row = slotRow.get(owner).get(Integer.parseInt(first[1]));
            String method = row.get("method");
            appendPlate(fn, "H3API vtable: " + simple(owner) + "::" + method + " (decl " + simple(row.get("decl")) + ");" + where);
            SourceType src = fn.getSymbol().getSource();
            if (src == SourceType.DEFAULT || src == SourceType.ANALYSIS) {
                Namespace ns = NamespaceUtils.createNamespaceHierarchy(owner, null, currentProgram, SourceType.IMPORTED);
                if (!(ns instanceof GhidraClass)) ns = NamespaceUtils.convertNamespaceToClass(ns);
                fn.getSymbol().setNameAndNamespace(method, ns, SourceType.IMPORTED);
                count("C_named");
            } else { report.println("C-KEEPNAME " + fa + " " + fn.getName(true) + " (slot says " + simple(owner) + "::" + method + ")"); count("C_name_kept"); }
            applySignature(fn, owner, row);
        }
    }

    private Set<String> ancestors(String c, Map<String, Set<String>> parents) {
        Set<String> out = new HashSet<>();
        Deque<String> q = new ArrayDeque<>(parents.getOrDefault(c, Collections.emptySet()));
        while (!q.isEmpty()) { String p = q.pop(); if (out.add(p)) q.addAll(parents.getOrDefault(p, Collections.emptySet())); }
        return out;
    }

    private void applySignature(Function fn, String owner, Map<String, String> row) throws Exception {
        if (fn.getSignatureSource() == SourceType.USER_DEFINED || fn.getSignatureSource() == SourceType.IMPORTED) { count("C_sig_kept"); return; }
        if (row.get("ret").isEmpty()) { count("C_sig_none"); return; }
        DataType ret = resolve(row.get("ret"));
        String[] args = row.get("args").isEmpty() ? new String[0] : row.get("args").split("; ");
        List<Variable> ps = new ArrayList<>();
        int stack = 0;
        for (int i = 0; i < args.length; i++) {
            DataType t = resolve(args[i]);
            if (t == null) { count("C_sig_unresolved"); return; }
            ps.add(new ParameterImpl("a" + (i + 1), t, currentProgram));
            stack += (Math.max(1, t.getLength()) + 3) & ~3;
        }
        int purge = fn.getStackPurgeSize();
        if (purge != Function.UNKNOWN_STACK_DEPTH_CHANGE && purge != Function.INVALID_STACK_DEPTH_CHANGE && purge != stack) {
            report.println("C-PURGE " + fn.getEntryPoint() + " " + fn.getName(true) + " ret_n=" + purge + " expected=" + stack);
            count("C_sig_purge_mismatch"); return;
        }
        if (!(fn.getParentNamespace() instanceof GhidraClass) || !fn.getParentNamespace().getName().equals(simple(owner).replaceAll(".*::", ""))) {
            report.println("C-NS " + fn.getEntryPoint() + " " + fn.getName(true) + " not in class " + simple(owner) + ", signature skipped");
            count("C_sig_ns_mismatch"); return;
        }
        fn.updateFunction("__thiscall", new ReturnParameterImpl(ret, currentProgram), ps,
            FunctionUpdateType.DYNAMIC_STORAGE_FORMAL_PARAMS, true, SourceType.IMPORTED);
        count("C_sig_applied");
    }

    // ---------- types ----------
    private void buildIndex() {
        Iterator<DataType> it = dtm.getAllDataTypes();
        while (it.hasNext()) {
            DataType dt = it.next();
            String cat = dt.getCategoryPath().getPath();
            if (!cat.startsWith("/h3types.pdb") || cat.startsWith(VCAT.getPath())) continue;
            String ns = cat.substring("/h3types.pdb".length()).replaceFirst("^/", "").replace("/", "::");
            index.put(canon((ns.isEmpty() ? "" : ns + "::") + dt.getName()), dt);
        }
    }

    private static String canon(String s) {
        return s.replaceAll("\\b(struct|class|union|enum)\\s+", "").replace(" ", "").replace("_*", "*");
    }

    private DataType lookup(String cpp) { return index.get(canon(cpp)); }

    private static String simple(String c) { return c.startsWith("h3::") ? c.substring(4) : c; }

    private DataType builtin(String t) {
        switch (t) {
            case "void": return VoidDataType.dataType;
            case "int": return IntegerDataType.dataType;
            case "unsigned int": return UnsignedIntegerDataType.dataType;
            case "char": return CharDataType.dataType;
            case "signed char": return SignedCharDataType.dataType;
            case "unsigned char": return UnsignedCharDataType.dataType;
            case "short": return ShortDataType.dataType;
            case "unsigned short": return UnsignedShortDataType.dataType;
            case "long": return LongDataType.dataType;
            case "unsigned long": return UnsignedLongDataType.dataType;
            case "__int64": return LongLongDataType.dataType;
            case "float": return FloatDataType.dataType;
            case "double": return DoubleDataType.dataType;
            case "bool": return BooleanDataType.dataType;
            case "wchar_t": return WideChar16DataType.dataType;
        }
        return null;
    }

    private DataType resolve(String t) {
        t = t.trim().replaceAll("\\bconst\\b", "").replaceAll("\\s+", " ").trim();
        if (t.contains("(__") || t.contains("(*)(")) return new PointerDataType(VoidDataType.dataType);
        int depth = 0;
        while (t.endsWith("*") || t.endsWith("&")) { depth++; t = t.substring(0, t.length() - 1).trim(); }
        DataType base = builtin(t);
        if (base == null) base = lookup(t);
        if (base == null) { unresolved.add(t); if (depth == 0) return null; base = VoidDataType.dataType; }
        for (int i = 0; i < depth; i++) base = new PointerDataType(base);
        return base;
    }

    private void appendPlate(Function fn, String text) {
        String old = fn.getComment();
        if (old != null && old.contains(text)) return;
        fn.setComment(old == null || old.isEmpty() ? text : old + "\n" + text);
    }

    private static List<Map<String, String>> readCsv(String path) throws IOException {
        List<Map<String, String>> out = new ArrayList<>();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(path), "UTF-8"))) {
            List<String> head = parseCsv(r.readLine());
            for (String line; (line = r.readLine()) != null; ) {
                if (line.isEmpty()) continue;
                List<String> f = parseCsv(line);
                Map<String, String> m = new HashMap<>();
                for (int i = 0; i < head.size(); i++) m.put(head.get(i), i < f.size() ? f.get(i) : "");
                out.add(m);
            }
        }
        return out;
    }

    private static List<String> parseCsv(String line) {
        List<String> out = new ArrayList<>();
        StringBuilder cur = new StringBuilder();
        boolean q = false;
        for (int i = 0; i < line.length(); i++) {
            char c = line.charAt(i);
            if (q) { if (c == '"') { if (i + 1 < line.length() && line.charAt(i + 1) == '"') { cur.append('"'); i++; } else q = false; } else cur.append(c); }
            else if (c == '"') q = true;
            else if (c == ',') { out.add(cur.toString()); cur.setLength(0); }
            else cur.append(c);
        }
        out.add(cur.toString());
        return out;
    }
}
