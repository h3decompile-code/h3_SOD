// Diagnostics of merged functions: for the addresses (one per line, hex) prints the previous instruction
// and, if it is a CALL/JMP, its target. Arguments: <addresses.txt> <out.txt>
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ProbeMergedEntries extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        Map<String, Integer> targets = new TreeMap<>();
        try (PrintWriter w = new PrintWriter(new FileWriter(a[1]))) {
            for (String s : Files.readAllLines(Paths.get(a[0]))) {
                if (s.isBlank()) continue;
                Address addr = toAddr(Long.parseLong(s.trim(), 16));
                Instruction prev = getInstructionBefore(addr);
                // Skip the alignment (int3/nop) between functions.
                while (prev != null && (prev.getMnemonicString().equals("INT3") || prev.getMnemonicString().equals("NOP")))
                    prev = getInstructionBefore(prev.getAddress());
                String desc = prev == null ? "none" : prev.getAddress() + " " + prev;
                String tgt = "";
                if (prev != null && prev.getFlowType().isCall()) {
                    Address[] flows = prev.getFlows();
                    if (flows.length > 0) {
                        Function f = getFunctionAt(flows[0]);
                        tgt = flows[0] + " " + (f != null ? f.getName() : "?");
                        targets.merge(tgt, 1, Integer::sum);
                    }
                }
                w.println(addr + "\t" + desc + "\t" + tgt);
            }
            w.println("\n# call targets right before merged entries:");
            targets.entrySet().stream().sorted((x, y) -> y.getValue() - x.getValue())
                .forEach(e -> w.println(e.getValue() + "\t" + e.getKey()));
        }
    }
}
