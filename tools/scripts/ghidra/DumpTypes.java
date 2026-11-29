// Prints the layout of types by name (fields, offsets, types) and, with the "--find <substring>" switch, the paths of all types containing that substring.
// Arguments: <out.txt> <type name | --find substring>...
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import java.io.*;
import java.util.*;

public class DumpTypes extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[0]), "UTF-8"))) {
            List<DataType> all = new ArrayList<>();
            currentProgram.getDataTypeManager().getAllDataTypes(all);
            for (int i = 1; i < a.length; i++) {
                if (a[i].equals("--lengths")) {  // all composite H3API types: path,length,field count
                    for (DataType dt : all)
                        if (dt instanceof Composite && dt.getCategoryPath().getPath().startsWith("/h3types.pdb"))
                            w.println("LEN\t" + dt.getPathName() + "\t" + dt.getLength() + "\t" + ((Composite) dt).getNumDefinedComponents());
                    continue;
                }
                if (a[i].equals("--find") && i + 1 < a.length) {
                    String s = a[++i];
                    for (DataType dt : all) if (dt.getPathName().contains(s)) w.println("FOUND " + dt.getPathName() + " len=" + dt.getLength());
                    continue;
                }
                for (DataType dt : all) {
                    if (!dt.getName().equals(a[i])) continue;
                    w.println("TYPE " + dt.getPathName() + " len=" + dt.getLength() + " " + dt.getClass().getSimpleName());
                    if (dt instanceof Composite)
                        for (DataTypeComponent c : ((Composite) dt).getComponents())
                            w.println(String.format("  +0x%03x %-24s %s", c.getOffset(), c.getFieldName(), c.getDataType().getPathName()));
                }
            }
        }
    }
}
