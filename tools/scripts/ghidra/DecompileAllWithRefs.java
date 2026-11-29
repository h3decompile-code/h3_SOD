// Decompiles every function of a program into one file, each followed by the data it references by instruction.
// Args: <out.c> <lo> <hi> [create: addresses joined by +]
// lo/hi (hex) limit the function entries. The create list makes functions at labels first (naked stubs the install
// code jumps to, handlers Ghidra left as labels): run without -readOnly on a copy of the project. After each
// function's pseudocode a line "// data refs: DAT_xxxxxxxx ..." lists the data addresses its instructions reference
// (the decompiler drops some reads, e.g. inside PUSHAD/POPAD stubs). Made for SoD_SP.dll (block A0a,
// re/notes/hd-sodsp-handlers.md), used by tools/scripts/hd_sodsp_options.py.
import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class DecompileAllWithRefs extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        long lo = Long.parseLong(a[1].replace("0x", ""), 16), hi = Long.parseLong(a[2].replace("0x", ""), 16);
        if (a.length > 3) {
            for (String q : a[3].split("\\+")) {
                Address ad = toAddr(Long.parseLong(q.replace("0x", ""), 16));
                if (getFunctionAt(ad) == null) {
                    disassemble(ad);
                    println("create " + ad + " -> " + (createFunction(ad, null) != null));
                }
            }
        }
        DecompInterface di = new DecompInterface();
        DecompileOptions op = new DecompileOptions();
        op.setMaxPayloadMBytes(512);
        di.setOptions(op);
        di.openProgram(currentProgram);
        Listing lst = currentProgram.getListing();
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[0]), "UTF-8"))) {
            FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
            while (it.hasNext()) {
                Function fn = it.next();
                long e = fn.getEntryPoint().getOffset();
                if (e < lo || e >= hi) continue;
                DecompileResults res = di.decompileFunction(fn, 120, monitor);
                w.println("// " + fn.getName(true) + " @ " + fn.getEntryPoint());
                w.println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : "// failed: " + res.getErrorMessage());
                TreeSet<String> refs = new TreeSet<>();
                for (Instruction in : lst.getInstructions(fn.getBody(), true))
                    for (Reference r : in.getReferencesFrom())
                        if (r.getReferenceType().isData()) refs.add(String.format("DAT_%08x", r.getToAddress().getOffset()));
                if (!refs.isEmpty()) w.println("// data refs: " + String.join(" ", refs));
            }
        }
        di.dispose();
    }
}
