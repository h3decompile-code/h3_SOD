// vfptr-setting events by function, for recovering the class hierarchy (vtable_classes.py analyze).
// Arguments: <vftables.txt (one address per line)> <out.jsonl>
// Inside a function, which object a register points to is tracked linearly (by address):
//   ECX on entry = THIS; the result of a CALL in EAX = a new object "R<call address>"; MOV r1,r2 copies; LEA r1,[r2+d] adds an offset;
//   any other write to a register, as well as a CALL for EAX/ECX/EDX, clears the binding.
// Events: {"t":"W","vt":..,"obj":..,"off":..} — a vftable write to [obj+off]; {"t":"C","to":..,"obj":..,"off":..} — a call with ECX=obj+off.
// Output line: {"func":..,"name":..,"events":[...]} (only functions that have a vftable write or a call with a bound ECX).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ExportVtableWriters extends GhidraScript {
    private static class Ref { final String obj; final long off; Ref(String o, long f) { obj = o; off = f; } }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        Set<Long> vts = new HashSet<>();
        for (String l : Files.readAllLines(Paths.get(a[0]))) if (!l.trim().isEmpty()) vts.add(Long.parseLong(l.trim().replace("0x", ""), 16));
        Listing listing = currentProgram.getListing();
        int nf = 0, nw = 0;
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                Map<String, Ref> regs = new HashMap<>();
                regs.put("ECX", new Ref("THIS", 0));
                List<String> ev = new ArrayList<>();
                boolean hasWrite = false;
                for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
                    String m = ins.getMnemonicString();
                    if (m.equals("MOV") && ins.getNumOperands() == 2) {
                        Object[] o0 = ins.getOpObjects(0), o1 = ins.getOpObjects(1);
                        String d0 = ins.getDefaultOperandRepresentation(0);
                        // vftable write: MOV dword ptr [R(+d)], imm32
                        if (d0.contains("[") && o1.length == 1 && o1[0] instanceof Scalar && vts.contains(((Scalar) o1[0]).getUnsignedValue())) {
                            Ref r = memRef(o0, regs);
                            ev.add("{\"t\":\"W\",\"vt\":\"0x" + Long.toHexString(((Scalar) o1[0]).getUnsignedValue()) + "\",\"obj\":\""
                                + (r == null ? "?" : r.obj) + "\",\"off\":" + (r == null ? -1 : r.off) + ",\"at\":\"" + ins.getAddress() + "\"}");
                            hasWrite = true; nw++;
                            continue;
                        }
                        // MOV r1, r2
                        if (o0.length == 1 && o0[0] instanceof Register && o1.length == 1 && o1[0] instanceof Register) {
                            Ref r = regs.get(((Register) o1[0]).getBaseRegister().getName());
                            set(regs, (Register) o0[0], r);
                            continue;
                        }
                    }
                    if (m.equals("LEA") && ins.getNumOperands() == 2) {
                        Object[] o0 = ins.getOpObjects(0), o1 = ins.getOpObjects(1);
                        if (o0.length == 1 && o0[0] instanceof Register) { set(regs, (Register) o0[0], memRef(o1, regs)); continue; }
                    }
                    if (ins.getFlowType().isCall()) {
                        Ref ecx = regs.get("ECX");
                        Address[] fl = ins.getFlows();
                        if (ecx != null && fl.length > 0)
                            ev.add("{\"t\":\"C\",\"to\":\"" + fl[0] + "\",\"obj\":\"" + ecx.obj + "\",\"off\":" + ecx.off + ",\"at\":\"" + ins.getAddress() + "\"}");
                        regs.remove("ECX"); regs.remove("EDX");
                        regs.put("EAX", new Ref("R" + ins.getAddress(), 0));
                        continue;
                    }
                    // Any other write to a register clears the binding.
                    for (Object r : ins.getResultObjects())
                        if (r instanceof Register) regs.remove(((Register) r).getBaseRegister().getName());
                }
                if (!hasWrite && ev.isEmpty()) continue;
                w.println("{\"func\":\"" + f.getEntryPoint() + "\",\"name\":\"" + f.getName(true).replace("\\", "\\\\").replace("\"", "\\\"")
                    + "\",\"events\":[" + String.join(",", ev) + "]}");
                nf++;
            }
        }
        println("functions: " + nf + ", vftable writes: " + nw);
    }

    private static void set(Map<String, Ref> regs, Register r, Ref v) {
        String n = r.getBaseRegister().getName();
        if (r.getBitLength() != 32) { regs.remove(n); return; }
        if (v == null) regs.remove(n); else regs.put(n, v);
    }

    /** [R + d] / [R] -> the object of register R with an offset; indexed addressing and anything else -> null. */
    private static Ref memRef(Object[] objs, Map<String, Ref> regs) {
        Register base = null; long disp = 0; int nreg = 0;
        for (Object o : objs) {
            if (o instanceof Register) { base = (Register) o; nreg++; }
            else if (o instanceof Scalar) disp += ((Scalar) o).getSignedValue();
        }
        if (nreg != 1 || base.getName().equals("ESP")) return null;
        if (base.getName().equals("EBP")) return new Ref("STK", disp);  // a local object in the function's frame
        Ref r = regs.get(base.getBaseRegister().getName());
        return r == null ? null : new Ref(r.obj, r.off + disp);
    }
}
