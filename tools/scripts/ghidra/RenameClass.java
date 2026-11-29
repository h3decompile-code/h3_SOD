// Moves all symbols of a class namespace into another one (created if needed) and renames the constructor/destructor.
// Arguments: <report.txt> <old full path, e.g. h3::H3ResourceItem_00641D80> <new one, e.g. h3::H3TextFile> [<old> <new>]...
// A function named after the old class -> the name of the new one (constructor), "~Old" -> "~New"; other names are kept.
// If the new class already has a symbol with the same name at another address, the conflict is written to the report and the name gets the suffix _<address>.
// An empty old namespace is deleted. With -readOnly it is a dry run.
import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class RenameClass extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        SymbolTable st = currentProgram.getSymbolTable();
        try (PrintWriter rep = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[0]), "UTF-8"))) {
            for (int i = 1; i + 1 < a.length; i += 2) {
                String from = a[i], to = a[i + 1];
                List<Namespace> found = NamespaceUtils.getNamespaceByPath(currentProgram, null, from);
                if (found.isEmpty()) { rep.println("NONS " + from); continue; }
                Namespace src = found.get(0);
                Namespace dst = NamespaceUtils.createNamespaceHierarchy(to, null, currentProgram, SourceType.IMPORTED);
                if (src instanceof GhidraClass && !(dst instanceof GhidraClass)) dst = NamespaceUtils.convertNamespaceToClass(dst);
                String oldSimple = from.substring(from.lastIndexOf("::") + 2), newSimple = to.substring(to.lastIndexOf("::") + 2);
                List<Symbol> syms = new ArrayList<>();
                st.getSymbols(src).forEach(syms::add);
                int moved = 0;
                for (Symbol s : syms) {
                    String name = s.getName();
                    if (name.equals(oldSimple)) name = newSimple;
                    else if (name.equals("~" + oldSimple)) name = "~" + newSimple;
                    for (Symbol other : st.getSymbols(name, dst))
                        if (!other.getAddress().equals(s.getAddress())) {
                            rep.println("CONFLICT " + to + "::" + name + " at " + other.getAddress() + " vs " + s.getAddress());
                            name = name + "_" + s.getAddress();
                        }
                    String before = s.getName();
                    s.setNameAndNamespace(name, dst, s.getSource() == SourceType.DEFAULT ? SourceType.IMPORTED : s.getSource());
                    rep.println("MOVE " + s.getAddress() + " " + from + "::" + before + " -> " + to + "::" + name);
                    moved++;
                }
                if (!st.getSymbols(src).hasNext()) src.getSymbol().delete();
                rep.println("# " + from + " -> " + to + ": " + moved + " symbols");
            }
        }
    }
}
