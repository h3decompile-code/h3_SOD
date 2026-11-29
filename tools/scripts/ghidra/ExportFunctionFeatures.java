// Export of function features for build matching (JSONL, one function per line).
// Address constants inside the image are masked as "A" so that shifts of code and data do not affect the hash.
// Argument: <out.jsonl>
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.StringDataInstance;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.security.MessageDigest;
import java.util.*;
import java.util.regex.*;

public class ExportFunctionFeatures extends GhidraScript {
    private static final Pattern HEX = Pattern.compile("0x([0-9a-fA-F]+)");
    private static final long IMG_LO = 0x400000L, IMG_HI = 0x700000L;

    @Override
    public void run() throws Exception {
        Listing listing = currentProgram.getListing();
        try (PrintWriter w = new PrintWriter(new OutputStreamWriter(new FileOutputStream(getScriptArgs()[0]), "UTF-8"))) {
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                if (f.isExternal()) continue;
                StringBuilder masked = new StringBuilder(), shape = new StringBuilder();
                List<String> calls = new ArrayList<>(), strs = new ArrayList<>(), dataRefs = new ArrayList<>();
                int n = 0;
                for (Instruction ins : listing.getInstructions(f.getBody(), true)) {
                    n++;
                    shape.append(ins.getMnemonicString()).append(';');
                    masked.append(ins.getMnemonicString());
                    for (int i = 0; i < ins.getNumOperands(); i++) masked.append(' ').append(mask(ins.getDefaultOperandRepresentation(i)));
                    masked.append(';');
                    if (ins.getFlowType().isCall()) {
                        Address[] fl = ins.getFlows();
                        calls.add(fl.length > 0 ? fl[0].toString() : "?");
                    }
                    for (Reference r : ins.getReferencesFrom()) {
                        if (r.getReferenceType().isFlow()) continue;
                        Address to = r.getToAddress();
                        if (!to.isMemoryAddress()) continue;
                        Data d = listing.getDataAt(to);
                        if (d != null && d.hasStringValue()) {
                            Object v = d.getValue();
                            if (v != null) strs.add(v.toString());
                        } else if (getFunctionAt(to) == null) {
                            dataRefs.add(to.toString());
                        }
                    }
                }
                w.print("{\"entry\":\"" + f.getEntryPoint() + "\",\"size\":" + f.getBody().getNumAddresses()
                    + ",\"ninstr\":" + n + ",\"name\":" + js(f.getName(true))
                    + ",\"source\":\"" + f.getSymbol().getSource() + "\""
                    + ",\"conv\":" + js(f.getCallingConventionName())
                    + ",\"comment\":" + js(f.getComment() == null ? "" : f.getComment())
                    + ",\"masked\":\"" + sha1(masked.toString()) + "\",\"shape\":\"" + sha1(shape.toString()) + "\"");
                w.print(",\"calls\":" + jarr(calls) + ",\"strings\":" + jarr(strs) + ",\"data\":" + jarr(dataRefs) + "}\n");
            }
        }
    }

    private static String mask(String op) {
        Matcher m = HEX.matcher(op);
        StringBuffer sb = new StringBuffer();
        while (m.find()) {
            long v;
            try { v = Long.parseUnsignedLong(m.group(1), 16); } catch (NumberFormatException e) { v = -1; }
            m.appendReplacement(sb, (v >= IMG_LO && v < IMG_HI) ? "A" : m.group(0));
        }
        m.appendTail(sb);
        return sb.toString();
    }

    private static String sha1(String s) throws Exception {
        byte[] h = MessageDigest.getInstance("SHA-1").digest(s.getBytes("UTF-8"));
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < 10; i++) sb.append(String.format("%02x", h[i]));
        return sb.toString();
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

    private static String jarr(List<String> l) {
        StringBuilder sb = new StringBuilder("[");
        for (int i = 0; i < l.size(); i++) { if (i > 0) sb.append(','); sb.append(js(l.get(i))); }
        return sb.append(']').toString();
    }
}
