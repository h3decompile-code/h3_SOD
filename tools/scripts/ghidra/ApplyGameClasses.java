// Markup of the game's classes by vftable (the plan from vtable_classes.py plan). Arguments: <game_classes_plan.csv> <report.txt>
// vtable: the label h3::<Class>::vftable (if there is none yet) and a pointer array of the required length (tables already typed
//         with an H3API vtbl struct are not touched).
// func (method/ctor/dtor): the function is created if needed; the name h3::<Class>::<name> is set only if the current
//         name is a default/analysis one; convention __thiscall; the comment is always added (without duplicates).
// With -readOnly it works as a dry run.
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ApplyGameClasses extends GhidraScript {
    private final Map<String, Integer> stats = new TreeMap<>();
    private void count(String k) { stats.merge(k, 1, Integer::sum); }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        List<String> lines = Files.readAllLines(Paths.get(a[0]));
        try (PrintWriter rep = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            for (String line : lines.subList(1, lines.size())) {
                if (line.trim().isEmpty()) continue;
                List<String> f = parseCsv(line);
                String kind = f.get(0), name = f.get(2), type = f.get(3), comment = f.get(4);
                Address at = toAddr(Long.parseLong(f.get(1).replace("0x", ""), 16));
                try {
                    if (kind.equals("vtable")) vtable(at, name, type, comment, rep);
                    else func(at, name, type, comment, rep);
                } catch (Exception e) { rep.println("FAIL " + at + " " + name + ": " + e); count("fail"); }
            }
            for (Map.Entry<String, Integer> e : stats.entrySet()) rep.println("# " + e.getKey() + " = " + e.getValue());
        }
        println("stats: " + stats);
    }

    private void vtable(Address at, String name, String type, String comment, PrintWriter rep) throws Exception {
        String full = "h3::" + name;
        boolean has = false;
        for (Symbol s : currentProgram.getSymbolTable().getSymbols(at)) if (s.getName(true).equals(full)) has = true;
        if (!has) {
            int sep = full.lastIndexOf("::");
            Namespace ns = NamespaceUtils.createNamespaceHierarchy(full.substring(0, sep), null, currentProgram, SourceType.IMPORTED);
            Symbol s = currentProgram.getSymbolTable().createLabel(at, full.substring(sep + 2), ns, SourceType.IMPORTED);
            if (currentProgram.getSymbolTable().getPrimarySymbol(at).getSource() == SourceType.DEFAULT) s.setPrimary();
            count("vtable_labeled");
        }
        Data d = getDataAt(at);
        boolean typedStruct = d != null && d.getDataType() instanceof Structure && d.getDataType().getCategoryPath().getPath().startsWith("/h3types.pdb/h3vtbl");
        int n = Integer.parseInt(type.replaceAll("\\D", ""));
        if (!typedStruct && n > 0) {
            clearListing(at, at.add(4L * n - 1));
            createData(at, new ArrayDataType(PointerDataType.dataType, n, 4));
            count("vtable_typed_array");
        }
        if (getEOLComment(at) == null) setEOLComment(at, comment);
    }

    private void func(Address at, String name, String type, String comment, PrintWriter rep) throws Exception {
        Function fn = getFunctionAt(at);
        if (fn == null) {
            if (getFunctionContaining(at) != null) { rep.println("INSIDE " + at + " " + name + " in " + getFunctionContaining(at).getName(true)); count("func_inside_other"); return; }
            disassemble(at);
            fn = createFunction(at, null);
            if (fn == null) { rep.println("NOFUNC " + at + " " + name); count("func_create_failed"); return; }
            count("func_created");
        }
        appendPlate(fn, comment);
        SourceType src = fn.getSymbol().getSource();
        // Our own auto-names from a previous run (vfunc_<k>, default vDestroy) may be refined; other names may not.
        boolean ownAuto = src == SourceType.IMPORTED && type.equals("method") && fn.getName().matches("vfunc_\\d+|vDestroy")
            && !name.endsWith("::" + fn.getName());
        if (src != SourceType.DEFAULT && src != SourceType.ANALYSIS && !ownAuto) {
            if (!fn.getName(true).equals("h3::" + name)) rep.println("KEEP " + at + " " + fn.getName(true) + " (plan: " + name + ")");
            count("kept_" + type); return;
        }
        if (ownAuto) count("renamed_auto");
        String full = "h3::" + name;
        int sep = full.lastIndexOf("::");
        Namespace ns = NamespaceUtils.createNamespaceHierarchy(full.substring(0, sep), null, currentProgram, SourceType.IMPORTED);
        if (!(ns instanceof GhidraClass)) ns = NamespaceUtils.convertNamespaceToClass(ns);
        fn.getSymbol().setNameAndNamespace(full.substring(sep + 2), ns, SourceType.IMPORTED);
        if (fn.getSignatureSource() == SourceType.DEFAULT || fn.getSignatureSource() == SourceType.ANALYSIS) fn.setCallingConvention("__thiscall");
        count("named_" + type);
    }

    private void appendPlate(Function fn, String text) {
        String old = fn.getComment();
        if (old != null && old.contains(text)) return;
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
        while (out.size() < 5) out.add("");
        return out;
    }
}
