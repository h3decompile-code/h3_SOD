// Modes:
//   strings <out> [regex]            : every defined string containing "HD+" or "Settings" (or matching the regex),
//                                      its referencing functions
//   dec <addr+addr...> <out> [depth] : pseudocode of the functions containing the addresses, plus their callees
//                                      inside this program up to depth (default 0), each once
//   refs <addr+addr...> <out>        : every reference to the given data addresses (ref address, function)
//   asm <addr+addr...> <out>         : the disassembly of the functions containing the addresses
//   reach <handlers> <markers> <out> <depth>: per handler (a file of hex addresses), the marker addresses (a file of
//                                      "name addr+addr..." lines) its instructions or its callees' reference
// Used by block A0b on a copy of the HD DLL project (Reference/HD_Stand/ghidra, program HD_SOD.dll; never re/ghidra):
// re/notes/hd-plus-handlers.md. Run read-only (missing functions at handlers are created in memory only).
import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class HdPlusProbe extends GhidraScript {
    PrintWriter w;

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        String mode = a[0];
        if (mode.equals("strings")) {
            w = open(a[1]);
            DataIterator it = currentProgram.getListing().getDefinedData(true);
            while (it.hasNext()) {
                Data d = it.next();
                Object v = d.getValue();
                if (!(v instanceof String)) continue;
                String s = (String) v;
                if (a.length > 2 ? !s.matches(a[2]) : !s.contains("HD+") && !s.contains("Settings")) continue;
                StringBuilder fns = new StringBuilder();
                for (Reference r : getReferencesTo(d.getAddress())) {
                    Function f = getFunctionContaining(r.getFromAddress());
                    fns.append(" ").append(r.getFromAddress()).append("/").append(f == null ? "-" : f.getEntryPoint().toString());
                }
                w.println(d.getAddress() + " \"" + s + "\"" + fns);
            }
            w.close();
        } else if (mode.equals("dec")) {
            w = open(a[2]);
            int depth = a.length > 3 ? Integer.parseInt(a[3]) : 0;
            DecompInterface di = new DecompInterface();
            DecompileOptions o = new DecompileOptions();
            o.setMaxPayloadMBytes(512);
            di.setOptions(o);
            di.openProgram(currentProgram);
            Set<Address> done = new HashSet<>();
            Deque<Object[]> q = new ArrayDeque<>();
            for (String s : a[1].split("[+]")) {
                Address fa = toAddr(Long.parseLong(s.replace("0x", ""), 16));
                Function f = getFunctionContaining(fa);
                if (f == null) {
                    disassemble(fa);
                    f = createFunction(fa, null);
                }
                if (f == null) {
                    w.println("// no function at " + s);
                    continue;
                }
                q.add(new Object[] {f, 0});
            }
            while (!q.isEmpty()) {
                Object[] e = q.poll();
                Function f = (Function) e[0];
                int dep = (Integer) e[1];
                if (!done.add(f.getEntryPoint())) continue;
                DecompileResults res = di.decompileFunction(f, 180, monitor);
                w.println("// " + f.getName(true) + " @ " + f.getEntryPoint() + " (depth " + dep + ")");
                w.println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : "// failed: " + res.getErrorMessage());
                if (dep < depth)
                    for (Function c : f.getCalledFunctions(monitor))
                        if (!c.isThunk() && !c.isExternal()) q.add(new Object[] {c, dep + 1});
            }
            di.dispose();
            w.close();
        } else if (mode.equals("refs")) {
            w = open(a[2]);
            for (String s : a[1].split("[+]")) {
                Address t = toAddr(Long.parseLong(s.replace("0x", ""), 16));
                for (Reference r : getReferencesTo(t)) {
                    Function f = getFunctionContaining(r.getFromAddress());
                    w.println(t + " " + r.getFromAddress() + " " + r.getReferenceType() + " " + (f == null ? "-" : f.getEntryPoint()));
                }
            }
            w.close();
        } else if (mode.equals("reach")) {
            // reach <handlers file: one hex address per line> <markers file: "name addr+addr..." per line> <out> <depth>
            // Per handler, every marker address referenced by the handler or a function it calls (depth levels), with
            // the depth and the function. A missing function at a handler is created (not saved: read-only run).
            w = open(a[3]);
            int depth = Integer.parseInt(a[4]);
            Map<Address, String> marker = new HashMap<>();
            for (String line : java.nio.file.Files.readAllLines(new File(a[2]).toPath())) {
                String[] p = line.trim().split("\\s+");
                if (p.length < 2) continue;
                for (String s : p[1].split("[+]")) marker.put(toAddr(Long.parseLong(s, 16)), p[0]);
            }
            for (String line : java.nio.file.Files.readAllLines(new File(a[1]).toPath())) {
                String hs = line.trim();
                if (hs.isEmpty()) continue;
                Address h = toAddr(Long.parseLong(hs, 16));
                Function f = getFunctionAt(h);
                if (f == null) {
                    disassemble(h);
                    f = createFunction(h, null);
                }
                if (f == null) {
                    w.println(hs + " NOFUNC");
                    continue;
                }
                Map<Address, Integer> seen = new LinkedHashMap<>();
                Deque<Function> q = new ArrayDeque<>();
                seen.put(f.getEntryPoint(), 0);
                q.add(f);
                Set<String> found = new TreeSet<>();
                StringBuilder calls = new StringBuilder();
                while (!q.isEmpty()) {
                    Function g = q.poll();
                    int dep = seen.get(g.getEntryPoint());
                    InstructionIterator ii = currentProgram.getListing().getInstructions(g.getBody(), true);
                    while (ii.hasNext()) {
                        Instruction ins = ii.next();
                        for (int oi = 0; oi < ins.getNumOperands(); ++oi)
                            for (Object ob : ins.getOpObjects(oi))
                                if (ob instanceof ghidra.program.model.scalar.Scalar) {
                                    long v = ((ghidra.program.model.scalar.Scalar) ob).getUnsignedValue();
                                    String m = marker.get(toAddr(v));
                                    if (m != null) found.add(m + "@" + dep + ":" + g.getEntryPoint() + "s");
                                }
                        for (Reference r : ins.getReferencesFrom()) {
                            Address t = r.getToAddress();
                            String m = marker.get(t);
                            if (m != null) found.add(m + "@" + dep + ":" + g.getEntryPoint() + (r.getReferenceType().isWrite() ? "w" : ""));
                            if (dep == 0 && r.getReferenceType().isCall() && !t.isExternalAddress() && t.getOffset() < 0x01000000L)
                                calls.append(" ").append(t);  // calls into the game image
                        }
                    }
                    if (dep < depth)
                        for (Function c : g.getCalledFunctions(monitor))
                            if (!c.isExternal() && !seen.containsKey(c.getEntryPoint())) {
                                seen.put(c.getEntryPoint(), dep + 1);
                                q.add(c);
                            }
                }
                w.println(hs + " " + f.getName() + " fns=" + seen.size() + " | " + String.join(" ", found) + " | exe:" + calls);
            }
            w.close();
        } else if (mode.equals("asm")) {
            w = open(a[2]);
            for (String s : a[1].split("[+]")) {
                Address fa = toAddr(Long.parseLong(s.replace("0x", ""), 16));
                Function f = getFunctionContaining(fa);
                if (f == null) {  // a handler Ghidra left as a label: made in memory (read-only run), as dec does
                    disassemble(fa);
                    f = createFunction(fa, null);
                }
                if (f == null) {
                    w.println("// no function at " + s);
                    continue;
                }
                w.println("// " + f.getName(true) + " @ " + f.getEntryPoint());
                InstructionIterator ii = currentProgram.getListing().getInstructions(f.getBody(), true);
                while (ii.hasNext()) {
                    Instruction i = ii.next();
                    w.println(i.getAddress() + "  " + i);
                }
            }
            w.close();
        }
    }

    PrintWriter open(String p) throws Exception {
        return new PrintWriter(new OutputStreamWriter(new FileOutputStream(p), "UTF-8"));
    }
}
