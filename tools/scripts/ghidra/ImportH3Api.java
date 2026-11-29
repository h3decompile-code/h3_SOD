// Import of H3API into the database: types from the PDB (data types only) + names of functions/vtables/globals from CSV.
// Arguments: <h3types.pdb | -> <h3api_symbols.csv> <report.txt> [split]
// split — the addresses in the CSV are considered reliable: if Ghidra merged functions, the merged function is split at the address.
// rename — also replace previously imported (IMPORTED) names; manual (USER_DEFINED) names are never touched.
// Names are set with SourceType.IMPORTED to distinguish them from manual markup (USER_DEFINED).
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.app.util.bin.format.pdb2.pdbreader.*;
import ghidra.app.util.importer.MessageLog;
import ghidra.app.util.pdb.pdbapplicator.*;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class ImportH3Api extends GhidraScript {
    private final Map<String, DataType> composites = new HashMap<>();
    private final Map<String, Integer> stats = new TreeMap<>();
    private PrintWriter report;
    private boolean split, rename;

    private void count(String k) { stats.merge(k, 1, Integer::sum); }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        report = new PrintWriter(new FileWriter(a[2]));
        for (int i = 3; i < a.length; i++) {
            if ("split".equals(a[i])) split = true;
            if ("rename".equals(a[i])) rename = true;
        }
        if (!"-".equals(a[0])) applyPdbTypes(new File(a[0]));  // "-" means the types are already in the database, names only
        indexComposites();
        applySymbols(new File(a[1]));
        for (Map.Entry<String, Integer> e : stats.entrySet()) report.println("# " + e.getKey() + " = " + e.getValue());
        report.close();
        println("stats: " + stats);
    }

    private void applyPdbTypes(File pdbFile) throws Exception {
        PdbApplicatorOptions ao = new PdbApplicatorOptions();
        ao.setProcessingControl(PdbApplicatorControl.DATA_TYPES_ONLY);
        MessageLog log = new MessageLog();
        try (AbstractPdb pdb = PdbParser.parse(pdbFile, new PdbReaderOptions(), monitor)) {
            pdb.deserialize();
            DefaultPdbApplicator app = new DefaultPdbApplicator(pdb, currentProgram,
                currentProgram.getDataTypeManager(), currentProgram.getImageBase(), ao, monitor, log);
            app.applyNoAnalysisState();
        }
        report.println("# pdb log:\n" + log.toString());
    }

    private void indexComposites() {
        Iterator<Composite> it = currentProgram.getDataTypeManager().getAllComposites();
        while (it.hasNext()) {
            Composite c = it.next();
            String path = c.getCategoryPath().getPath();
            // Prefer types from h3:: (the PDB puts them into the .../h3 category).
            if (!composites.containsKey(c.getName()) || path.endsWith("/h3")) composites.put(c.getName(), c);
        }
        stats.put("composites_total", composites.size());
    }

    private void applySymbols(File csv) throws Exception {
        SymbolTable st = currentProgram.getSymbolTable();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(csv), "UTF-8"))) {
            r.readLine();
            for (String line; (line = r.readLine()) != null; ) {
                List<String> f = parseCsv(line);
                String kind = f.get(0), name = f.get(2), conv = f.get(3), conf = f.get(5), type = f.get(6), src = f.get(7);
                Address addr = toAddr(Long.parseLong(f.get(1).substring(2), 16));
                try {
                    switch (kind) {
                        case "func": applyFunction(addr, name, conv, conf, src, f.get(8)); break;
                        case "vtable": label(addr, name, "H3API vtable, " + src); count("vtable"); break;
                        case "global_ptr": applyGlobalPtr(addr, name, type, src); break;
                        case "data":
                            setEOLComment(addr, "H3API: " + type + " (" + src + ")");
                            count("data_comment"); break;
                    }
                } catch (Exception e) {
                    report.println("FAIL " + kind + " " + addr + " " + name + ": " + e.getMessage());
                    count("fail_" + kind);
                }
            }
        }
    }

    private void applyFunction(Address addr, String name, String conv, String conf, String src, String aliases) throws Exception {
        Function fn = getFunctionAt(addr);
        if (fn == null) {
            Function containing = getFunctionContaining(addr);
            if (containing != null) {
                report.println("INSIDE " + addr + " " + name + " is inside " + containing.getName() + "@" + containing.getEntryPoint());
                if (!split) { count("func_inside_other"); return; }
                if (getInstructionAt(addr) == null) { report.println("  not an instruction boundary"); count("func_inside_midinstr"); return; }
                fn = splitAt(containing, addr);
                if (fn == null) { count("func_split_failed"); return; }
                count("func_split");
            }
        }
        if (fn == null) {
            disassemble(addr);
            fn = createFunction(addr, null);
            if (fn == null) { report.println("NOFUNC " + addr + " " + name); count("func_create_failed"); return; }
            count("func_created");
        }
        if (name.isEmpty()) { count("func_unnamed"); return; }
        SourceType cur = fn.getSymbol().getSource();
        boolean replaceable = cur == SourceType.DEFAULT || cur == SourceType.ANALYSIS || (rename && cur == SourceType.IMPORTED);
        if (!replaceable) {
            // A name already exists (import, FID): keep it and write the H3API name into the comment.
            appendPlate(fn, "H3API name: " + name + " (" + src + ")");
            count("func_kept_existing_name");
            return;
        }
        // A name with the "::" prefix is global (e.g. CRT "::_purecall"), otherwise everything goes into the h3 namespace.
        if (name.startsWith("::") && name.indexOf("::", 2) < 0) {
            fn.getSymbol().setNameAndNamespace(name.substring(2), currentProgram.getGlobalNamespace(), SourceType.IMPORTED);
            if (!conv.isEmpty()) fn.setCallingConvention(conv);
            appendPlate(fn, "Name: " + name.substring(2) + " [" + conv + "] " + src);
            count("func_named_global");
            return;
        }
        String full = name.startsWith("::") ? name.substring(2) : "h3::" + name;
        int sep = full.lastIndexOf("::");
        String nsPath = full.substring(0, sep), simple = full.substring(sep + 2);
        if ("low".equals(conf)) simple = simple + "_maybe";
        Namespace ns = NamespaceUtils.createNamespaceHierarchy(nsPath, null, currentProgram, SourceType.IMPORTED);
        // Methods with this -> the namespace becomes a class (Ghidra then types this as a pointer to the class).
        if ("__thiscall".equals(conv) && !(ns instanceof GhidraClass) && !"h3".equals(ns.getName(true))) {
            ns = NamespaceUtils.convertNamespaceToClass(ns);
        }
        fn.getSymbol().setNameAndNamespace(simple, ns, SourceType.IMPORTED);
        if (!conv.isEmpty()) fn.setCallingConvention(conv);
        appendPlate(fn, "H3API: " + name + " [" + conv + ", confidence=" + conf + "] " + src
            + (aliases.isEmpty() ? "" : "\nalso wrapped by: " + aliases));
        count("func_named_" + conf);
    }

    /** Deletes a merged function and creates two: at the old entry and at the new address. The name and comment of the old one are kept. */
    private Function splitAt(Function containing, Address addr) throws Exception {
        Address oldEntry = containing.getEntryPoint();
        Symbol sym = containing.getSymbol();
        String oldName = sym.getName(); Namespace oldNs = sym.getParentNamespace(); SourceType oldSrc = sym.getSource();
        String oldComment = containing.getComment(), oldConv = containing.getCallingConventionName();
        removeFunction(containing);
        Function fn = createFunction(addr, null);
        Function back = createFunction(oldEntry, null);
        if (back != null && oldSrc != SourceType.DEFAULT) {
            back.getSymbol().setNameAndNamespace(oldName, oldNs, oldSrc);
            back.setComment(oldComment);
            back.setCallingConvention(oldConv);
        }
        if (back == null) report.println("  WARN could not recreate " + oldName + "@" + oldEntry);
        return fn;
    }

    private void applyGlobalPtr(Address addr, String name, String type, String src) throws Exception {
        label(addr, name, "H3API global pointer to " + type + ", " + src);
        DataType t = composites.get(type.replaceAll(".*::", ""));
        if (t != null) {
            clearListing(addr, addr.add(3));
            createData(addr, new PointerDataType(t));
            count("global_ptr_typed");
        } else count("global_ptr_untyped");
    }

    private void label(Address addr, String name, String comment) throws Exception {
        String full = "h3::" + name;
        int sep = full.lastIndexOf("::");
        Namespace ns = NamespaceUtils.createNamespaceHierarchy(full.substring(0, sep), null, currentProgram, SourceType.IMPORTED);
        Symbol s = currentProgram.getSymbolTable().createLabel(addr, full.substring(sep + 2), ns, SourceType.IMPORTED);
        s.setPrimary();
        setEOLComment(addr, comment);
    }

    private void appendPlate(Function fn, String text) {
        String old = fn.getComment();
        fn.setComment(old == null || old.isEmpty() ? text : old + "\n" + text);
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
        while (out.size() < 9) out.add("");
        return out;
    }
}
