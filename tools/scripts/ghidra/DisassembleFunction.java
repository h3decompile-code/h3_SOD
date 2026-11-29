// Writes the instructions of the functions at the given addresses (address, bytes, mnemonic with operands) to a text
// file. Arguments: <address> [<address> ...] <output file>. Headless use: -postScript DisassembleFunction.java
// 0x00427210 0x00426390 out.txt
//@category H3
import java.io.PrintWriter;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class DisassembleFunction extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 2) {
            printerr("usage: DisassembleFunction <address>... <output>");
            return;
        }
        try (PrintWriter out = new PrintWriter(args[args.length - 1], "UTF-8")) {
            for (int i = 0; i < args.length - 1; i++) {
                Address a = toAddr(args[i]);
                Function f = getFunctionContaining(a);
                if (f == null) {
                    out.println("; no function at " + args[i]);
                    continue;
                }
                out.println("; " + f.getName() + " @ " + f.getEntryPoint());
                InstructionIterator it = currentProgram.getListing().getInstructions(f.getBody(), true);
                while (it.hasNext()) {
                    Instruction ins = it.next();
                    StringBuilder bytes = new StringBuilder();
                    for (byte b : ins.getBytes()) bytes.append(String.format("%02x", b & 0xff));
                    out.println(String.format("%s  %-20s %s", ins.getAddress(), bytes, ins.toString()));
                }
                out.println();
            }
        }
    }
}
