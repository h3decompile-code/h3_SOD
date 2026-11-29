// Counts duplicate types that Ghidra marks with the ".conflict" suffix.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import java.util.*;

public class CountConflicts extends GhidraScript {
    @Override
    public void run() throws Exception {
        int total = 0, conflicts = 0;
        Iterator<DataType> it = currentProgram.getDataTypeManager().getAllDataTypes();
        while (it.hasNext()) {
            DataType t = it.next();
            total++;
            if (t.getName().contains(".conflict")) { conflicts++; if (conflicts <= 5) println("conflict: " + t.getPathName()); }
        }
        println("types=" + total + " conflicts=" + conflicts);
    }
}
