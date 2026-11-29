// Export of the instructions of selected functions (JSONL): for instruction-by-instruction comparison of builds (diff_builds.py).
// Arguments: <addrs.txt (one hex address per line)> <out.jsonl>
// Each instruction: [address, mnemonic+operands, [[reference address, string or null], ...]].
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ExportInstructions extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        Listing listing = currentProgram.getListing();
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"))) {
            for (String line : Files.readAllLines(Paths.get(a[0]))) {
                line = line.trim();
                if (line.isEmpty()) continue;
                Address at = toAddr(Long.parseLong(line.replace("0x", ""), 16));
                Function f = getFunctionAt(at);
                if (f == null) f = getFunctionContaining(at);
                if (f == null) { w.println("{\"query\":\"" + line + "\",\"missing\":true}"); continue; }
                StringBuilder sb = new StringBuilder();
                sb.append("{\"query\":\"").append(line).append("\",\"entry\":\"").append(f.getEntryPoint())
                  .append("\",\"name\":").append(js(f.getName(true))).append(",\"ins\":[");
                boolean first = true;
                for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
                    if (!first) sb.append(',');
                    first = false;
                    StringBuilder t = new StringBuilder(ins.getMnemonicString());
                    for (int i = 0; i < ins.getNumOperands(); i++) t.append(i == 0 ? " " : ",").append(ins.getDefaultOperandRepresentation(i));
                    sb.append("[\"").append(ins.getAddress()).append("\",").append(js(t.toString())).append(",[");
                    boolean fr = true;
                    for (Reference r : ins.getReferencesFrom()) {
                        Address to = r.getToAddress();
                        if (!to.isMemoryAddress()) continue;
                        if (!fr) sb.append(',');
                        fr = false;
                        Data d = listing.getDataAt(to);
                        String s = null;
                        if (d != null && d.hasStringValue() && d.getValue() != null) s = d.getValue().toString();
                        sb.append("[\"").append(to).append("\",").append(s == null ? "null" : js(s)).append(']');
                    }
                    sb.append("]]");
                }
                sb.append("]}");
                w.println(sb);
            }
        }
    }

    private static String js(String s) {
        StringBuilder sb = new StringBuilder("\"");
        for (char c : s.toCharArray()) {
            if (c == '"' || c == '\\') sb.append('\\').append(c);
            else if (c < 0x20) sb.append(String.format("\\u%04x", (int) c));
            else sb.append(c);
        }
        return sb.append('"').toString();
    }
}
