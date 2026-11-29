// Brings the program bytes in line with another file of the same build: for each differing range it removes the markup
// (instructions/data), writes the new bytes and restores the markup (disassembles, recreates data of the same type).
// Arguments: <patch.txt> — lines "patch <addr hex> <bytes hex>" and "refunc <addr hex> <size>": delete the functions with an entry
// in [addr, addr+size), disassemble again and create one function at addr. '#' starts a comment.
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.data.DataType;
import ghidra.program.model.listing.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

public class PatchProgramBytes extends GhidraScript {
    @Override
    public void run() throws Exception {
        List<String> lines = Files.readAllLines(Paths.get(getScriptArgs()[0]), StandardCharsets.UTF_8);
        Listing listing = currentProgram.getListing();
        for (String raw : lines) {
            String line = raw.trim();
            if (line.isEmpty() || line.startsWith("#")) continue;
            String[] p = line.split("\\s+");
            if (p[0].equals("patch")) {
                Address a = toAddr(Long.parseLong(p[1], 16));
                byte[] bytes = hex(p[2]);
                Address end = a.add(bytes.length - 1);
                // Remove all markup units overlapping the range, remembering what was there.
                List<Address> insns = new ArrayList<>();
                Map<Address, DataType> data = new LinkedHashMap<>();
                Address cur = a;
                Address lo = a, hi = end;
                while (cur.compareTo(end) <= 0) {
                    CodeUnit cu = listing.getCodeUnitContaining(cur);
                    if (cu == null) { cur = cur.add(1); continue; }
                    if (cu instanceof Instruction) insns.add(cu.getMinAddress());
                    else if (((Data) cu).isDefined()) data.put(cu.getMinAddress(), ((Data) cu).getDataType());
                    if (cu.getMinAddress().compareTo(lo) < 0) lo = cu.getMinAddress();
                    if (cu.getMaxAddress().compareTo(hi) > 0) hi = cu.getMaxAddress();
                    cur = cu.getMaxAddress().add(1);
                }
                clearListing(lo, hi);
                byte[] old = getBytes(a, bytes.length);
                setBytes(a, bytes);
                for (Address i : insns) new DisassembleCommand(i, new AddressSet(i, i), false).applyTo(currentProgram);
                for (Map.Entry<Address, DataType> d : data.entrySet()) createData(d.getKey(), d.getValue());
                println("patch " + a + ": " + toHex(old) + " -> " + p[2] + " (instructions " + insns.size() + ", data " + data.size() + ")");
            } else if (p[0].equals("refunc")) {
                Address a = toAddr(Long.parseLong(p[1], 16));
                int size = Integer.parseInt(p[2]);
                Address end = a.add(size - 1);
                for (Function f : new ArrayList<>(toList(currentProgram.getFunctionManager().getFunctions(new AddressSet(a, end), true)))) {
                    println("deleted function " + f.getName() + " @ " + f.getEntryPoint());
                    removeFunction(f);
                }
                clearListing(a, end);
                disassemble(a);
                Function f = createFunction(a, null);
                println("created function @ " + a + ": " + (f == null ? "ERROR" : f.getName() + ", " + f.getBody().getNumAddresses() + " bytes"));
                setPlateComment(a, "Bytes brought in line with _HD3_Data\\Heroes3.exe (the reference build): the copy from LC has a ret 4 patch here.");
            }
        }
    }

    private static List<Function> toList(FunctionIterator it) {
        List<Function> r = new ArrayList<>();
        while (it.hasNext()) r.add(it.next());
        return r;
    }

    private static byte[] hex(String s) {
        byte[] b = new byte[s.length() / 2];
        for (int i = 0; i < b.length; i++) b[i] = (byte) Integer.parseInt(s.substring(2 * i, 2 * i + 2), 16);
        return b;
    }

    private static String toHex(byte[] b) {
        StringBuilder sb = new StringBuilder();
        for (byte x : b) sb.append(String.format("%02x", x & 0xff));
        return sb.toString();
    }
}
