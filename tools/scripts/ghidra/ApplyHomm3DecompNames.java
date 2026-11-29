// homm3-decomp (CC0) names into the database from the port_homm3decomp.py tables. Arguments: <csv>[+<csv>...] <report.txt> [options]
// The CSV type is determined by its header:
//   homm3decomp_functions_<b>.csv — functions; homm3decomp_vtables_<b>.csv — <class>::vftable labels;
//   homm3decomp_runtime_<b>.csv   — only rows with kind=data (zlib data); the CRT/zlib functions are already in functions.
// Names are placed in the original's own namespaces (hero::getDefenseFactor, std::basic_string<...>::_Copy), without h3::.
// Rules for functions:
//   - decision=conflict, confidence below min, pieces of foreign CRT sections (note runtime_part*) — skipped;
//   - a default/analysis name (FUN_..., FID) or our auto-name from classes (vfunc_N, class <Ancestor>_<ADDRESS>) —
//     the homm3-decomp name becomes primary, the previous name stays as a secondary label;
//   - an H3API or manual name stays primary, the homm3-decomp name is added as a secondary label;
//   - the calling convention is set only if the signature is not yet defined (DEFAULT/ANALYSIS);
//   - the line "homm3-decomp: ..." is added to the function comment (without duplicates).
// An address inside another Ghidra function: without the split option only a label is set; with split the function is split.
// Options: min=high|medium|low (default high); onlynew — only decision=new; equal — only code=equal;
// partial — also apply vftables with partial slot verification (*_partial); split; parts (pieces of CRT sections);
// keepauto (do not change our auto-names); force (rename H3API names too — for the table of fixes of erroneous names).
// With -readOnly it works as a dry run.
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

public class ApplyHomm3DecompNames extends GhidraScript {
    private static final List<String> RANK = Arrays.asList("low", "medium", "high");
    private final Map<String, Integer> stats = new TreeMap<>();
    private PrintWriter rep;
    private int minRank = 2;
    private boolean split, parts, keepAuto, onlyNew, onlyEqual, partial, force;

    private void count(String k) { stats.merge(k, 1, Integer::sum); }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        for (int i = 2; i < a.length; i++) {
            // min=high, min:high or (cmd splits arguments at '=') two arguments: min high
            if (a[i].startsWith("min=") || a[i].startsWith("min:")) minRank = RANK.indexOf(a[i].substring(4));
            else if (a[i].equals("min") && i + 1 < a.length) minRank = RANK.indexOf(a[++i]);
            else if (a[i].equals("split")) split = true;
            else if (a[i].equals("parts")) parts = true;
            else if (a[i].equals("keepauto")) keepAuto = true;
            else if (a[i].equals("force")) force = true;
            else if (a[i].equals("onlynew")) onlyNew = true;
            else if (a[i].equals("equal")) onlyEqual = true;
            else if (a[i].equals("partial")) partial = true;
            else throw new IllegalArgumentException("unknown option " + a[i]);
        }
        if (minRank < 0) throw new IllegalArgumentException("min=high|medium|low");
        rep = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), StandardCharsets.UTF_8));
        try {
            for (String path : a[0].split("\\+")) applyFile(Paths.get(path));
            for (Map.Entry<String, Integer> e : stats.entrySet()) rep.println("# " + e.getKey() + " = " + e.getValue());
        } finally {
            rep.close();
        }
        println("stats: " + stats);
    }

    private void applyFile(Path path) throws Exception {
        List<String> lines = Files.readAllLines(path, StandardCharsets.UTF_8);
        List<String> head = parseCsv(lines.get(0));
        String kind = head.contains("slots_verified") ? "vtables" : head.contains("library") ? "runtime" : "functions";
        rep.println("## " + path.getFileName() + " (" + kind + ")");
        for (String line : lines.subList(1, lines.size())) {
            if (line.trim().isEmpty()) continue;
            List<String> v = parseCsv(line);
            Map<String, String> r = new HashMap<>();
            for (int i = 0; i < head.size(); i++) r.put(head.get(i), i < v.size() ? v.get(i) : "");
            if (r.get("address").isEmpty()) { count(kind + "_no_address"); continue; }
            Address at = toAddr(Long.decode(r.get("address")));
            try {
                if (kind.equals("vtables")) vtable(at, r);
                else if (kind.equals("runtime")) { if ("data".equals(r.get("kind"))) data(at, r); }
                else function(at, r);
            } catch (Exception e) {
                rep.println("FAIL " + at + " " + r.get("name") + ": " + e);
                count("fail_" + kind);
            }
        }
    }

    // ------------------------------------------------------------------ functions

    private void function(Address at, Map<String, String> r) throws Exception {
        String name = r.get("name"), conf = r.get("confidence"), note = r.get("note");
        if ("conflict".equals(r.get("decision"))) { rep.println("SKIP_CONFLICT " + at + " " + name); count("skip_conflict"); return; }
        if (RANK.indexOf(conf) < minRank) { count("skip_confidence_" + conf); return; }
        if (!parts && note.contains("runtime_part")) { count("skip_runtime_part"); return; }
        if (onlyNew && !"new".equals(r.get("decision"))) { count("skip_not_new"); return; }
        if (onlyEqual && !"equal".equals(r.get("code"))) { count("skip_code_" + r.get("code")); return; }
        List<String> path = splitTop(name);
        String simple = clean(path.get(path.size() - 1));
        String conv = r.get("convention");
        Namespace ns = namespaceFor(path.subList(0, path.size() - 1), "__thiscall".equals(conv));
        String plate = "homm3-decomp: " + (r.get("demangled").isEmpty() ? r.get("decorated") : r.get("demangled"))
            + " [" + r.get("source") + (r.get("review").isEmpty() ? "" : ", review " + r.get("review"))
            + "; GOG " + r.get("gog_address") + " via " + r.get("method") + "/" + conf + "]";

        Function fn = getFunctionAt(at);
        if (fn == null) {
            Function containing = getFunctionContaining(at);
            if (containing != null && !split) {
                addLabel(at, simple, ns);
                rep.println("INSIDE " + at + " " + name + " in " + containing.getName(true) + " (label only)");
                count("label_inside_function");
                return;
            }
            if (containing != null) {
                if (getInstructionAt(at) == null) { rep.println("MIDINSTR " + at + " " + name); count("skip_mid_instruction"); return; }
                fn = splitAt(containing, at);
                count(fn == null ? "split_failed" : "split");
            } else {
                disassemble(at);
                fn = createFunction(at, null);
                if (fn != null) count("func_created");
            }
            if (fn == null) { rep.println("NOFUNC " + at + " " + name); count("func_create_failed"); return; }
        }
        Symbol sym = fn.getSymbol();
        String oldName = sym.getName(true);
        boolean def = sym.getSource() == SourceType.DEFAULT;
        boolean analysis = sym.getSource() == SourceType.ANALYSIS;
        boolean auto = !keepAuto && sym.getSource() == SourceType.IMPORTED && isOurAutoName(fn);
        // force: rename the H3API name too (erroneous H3API names, see docs\findings.md); manual (USER_DEFINED) ones — never
        boolean forced = force && sym.getSource() != SourceType.USER_DEFINED;
        if (def || analysis || auto || forced) {
            Namespace oldNs = sym.getParentNamespace();
            String oldSimple = sym.getName();
            sym.setNameAndNamespace(simple, ns, SourceType.IMPORTED);
            if (!def) addLabel(at, oldSimple, oldNs);  // the previous name (FID or a class auto-name) stays as a secondary label
            if (!conv.isEmpty() && (fn.getSignatureSource() == SourceType.DEFAULT || fn.getSignatureSource() == SourceType.ANALYSIS)) {
                fn.setCallingConvention(conv);
            }
            rep.println("RENAME " + at + " " + oldName + " -> " + fn.getName(true));
            count(def ? "renamed_default" : analysis ? "renamed_analysis" : auto ? "renamed_our_auto" : "renamed_forced");
        } else {
            addLabel(at, simple, ns);
            rep.println("SECONDARY " + at + " " + oldName + " + " + name);
            count("secondary_label");
        }
        appendPlate(fn, plate);
    }

    /** ApplyGameClasses auto-names: a vfunc_N method or a class of the form <Ancestor>_<8 hex>; H3API names are not touched. */
    private boolean isOurAutoName(Function fn) {
        String c = fn.getComment();
        if (c != null && c.contains("H3API")) return false;
        String n = fn.getName();
        String parent = fn.getParentNamespace().getName();
        return n.matches("vfunc_\\d+") || parent.matches(".*_[0-9A-F]{8}");
    }

    /** Splits a merged function: a new one at the address, the old one is recreated at its own entry (like ImportH3Api split). */
    private Function splitAt(Function containing, Address at) throws Exception {
        Address oldEntry = containing.getEntryPoint();
        Symbol s = containing.getSymbol();
        String oldName = s.getName(); Namespace oldNs = s.getParentNamespace(); SourceType oldSrc = s.getSource();
        String oldComment = containing.getComment(), oldConv = containing.getCallingConventionName();
        removeFunction(containing);
        Function fn = createFunction(at, null);
        Function back = createFunction(oldEntry, null);
        if (back != null && oldSrc != SourceType.DEFAULT) {
            back.getSymbol().setNameAndNamespace(oldName, oldNs, oldSrc);
            back.setComment(oldComment);
            back.setCallingConvention(oldConv);
        }
        if (back == null) rep.println("  WARN could not recreate " + oldName + "@" + oldEntry);
        return fn;
    }

    // ------------------------------------------------------------------ vftables and data

    private void vtable(Address at, Map<String, String> r) throws Exception {
        if (!partial && r.get("method").endsWith("_partial")) { count("skip_vtable_partial"); return; }
        List<String> path = splitTop(r.get("name"));
        Namespace ns = namespaceFor(path, true);
        Symbol s = findSymbol(at, "vftable", ns);
        if (s == null) {
            s = currentProgram.getSymbolTable().createLabel(at, "vftable", ns, SourceType.IMPORTED);
            Symbol primary = currentProgram.getSymbolTable().getPrimarySymbol(at);
            if (primary == null || primary.getSource() == SourceType.DEFAULT) s.setPrimary();
            count("vtable_labeled");
        } else count("vtable_label_exists");
        appendEol(at, "homm3-decomp vftable " + r.get("class_name") + " [" + r.get("slots") + " slots, verified "
            + r.get("slots_verified") + ", " + r.get("method") + "]");
        rep.println("VTABLE " + at + " " + r.get("name"));
    }

    private void data(Address at, Map<String, String> r) throws Exception {
        if (RANK.indexOf(r.get("confidence")) < minRank) { count("skip_data_confidence"); return; }
        List<String> path = splitTop(r.get("name"));
        Namespace ns = namespaceFor(path.subList(0, path.size() - 1), false);
        String simple = clean(path.get(path.size() - 1));
        if (findSymbol(at, simple, ns) == null) {
            Symbol s = currentProgram.getSymbolTable().createLabel(at, simple, ns, SourceType.IMPORTED);
            Symbol primary = currentProgram.getSymbolTable().getPrimarySymbol(at);
            if (primary == null || primary.getSource() == SourceType.DEFAULT) s.setPrimary();
            count("data_labeled");
        } else count("data_label_exists");
        appendEol(at, "homm3-decomp: " + r.get("library") + " " + r.get("object") + " " + r.get("decorated"));
        rep.println("DATA " + at + " " + r.get("name"));
    }

    // ------------------------------------------------------------------ common

    private Namespace namespaceFor(List<String> parts, boolean lastIsClass) throws Exception {
        SymbolTable st = currentProgram.getSymbolTable();
        Namespace ns = currentProgram.getGlobalNamespace();
        for (int i = 0; i < parts.size(); i++) {
            String p = clean(parts.get(i));
            Namespace next = st.getNamespace(p, ns);
            if (next == null) next = st.createNameSpace(ns, p, SourceType.IMPORTED);
            ns = next;
        }
        if (lastIsClass && !parts.isEmpty() && !(ns instanceof GhidraClass)) ns = NamespaceUtils.convertNamespaceToClass(ns);
        return ns;
    }

    private Symbol findSymbol(Address at, String simple, Namespace ns) {
        for (Symbol s : currentProgram.getSymbolTable().getSymbols(at))
            if (s.getName().equals(simple) && s.getParentNamespace().equals(ns)) return s;
        return null;
    }

    private void addLabel(Address at, String simple, Namespace ns) throws Exception {
        if (findSymbol(at, simple, ns) == null) currentProgram.getSymbolTable().createLabel(at, simple, ns, SourceType.IMPORTED);
    }

    private void appendPlate(Function fn, String text) {
        String old = fn.getComment();
        if (old != null && old.contains(text)) return;
        fn.setComment(old == null || old.isEmpty() ? text : old + "\n" + text);
    }

    private void appendEol(Address at, String text) {
        String old = getEOLComment(at);
        if (old != null && old.contains(text)) return;
        setEOLComment(at, old == null || old.isEmpty() ? text : old + "\n" + text);
    }

    private static String clean(String s) {
        return SymbolUtilities.replaceInvalidChars(s, true);
    }

    /** 'A<x::y>::B::m' -> [A<x::y>, B, m]: '::' inside <> and () does not split; operator... is always the last part. */
    static List<String> splitTop(String q) {
        List<String> out = new ArrayList<>();
        StringBuilder cur = new StringBuilder();
        int depth = 0;
        for (int i = 0; i < q.length(); i++) {
            if (cur.length() == 0 && q.startsWith("operator", i)) { cur.append(q.substring(i)); break; }
            char c = q.charAt(i);
            if (c == '<' || c == '(') depth++;
            else if (c == '>' || c == ')') depth--;
            if (depth == 0 && q.startsWith("::", i)) { out.add(cur.toString()); cur.setLength(0); i++; continue; }
            cur.append(c);
        }
        out.add(cur.toString());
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
