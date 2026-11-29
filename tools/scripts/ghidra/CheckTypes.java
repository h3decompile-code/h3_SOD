// Prints the path and size of types by name. Arguments: type names.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.*;
import java.util.*;

public class CheckTypes extends GhidraScript {
    @Override
    public void run() throws Exception {
        Set<String> want = new HashSet<>(Arrays.asList(getScriptArgs()));
        Iterator<Composite> it = currentProgram.getDataTypeManager().getAllComposites();
        while (it.hasNext()) {
            Composite c = it.next();
            if (want.contains(c.getName()))
                println(String.format("%s size=%d (0x%x) fields=%d", c.getPathName(), c.getLength(), c.getLength(), c.getNumComponents()));
        }
    }
}
