// Sets function signatures (return, parameters, convention) from re/h3api/h3api_signatures_rus.csv (see h3api_sigs.py).
// Arguments: <signatures_rus.csv> <report.txt> [skip-imported — do not touch already imported signatures]
// Types are looked up among the H3API types from the PDB (category /h3types.pdb/...). Signatures with SourceType.USER_DEFINED are not touched.
// __thiscall: if the function's class namespace matches the type of the first argument, Ghidra sets this itself (dynamic
// storage). Otherwise (H3API passes something other than a class object in ECX, e.g. a file name in H3LoadedPcx::Load), explicit ECX + stack.
// With -readOnly it works as a dry run: the report is written, the database is not changed.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.*;
import ghidra.program.model.listing.Function.FunctionUpdateType;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class ApplyH3ApiSignatures extends GhidraScript {
    private final Map<String, DataType> index = new HashMap<>();
    private final Map<String, Integer> stats = new TreeMap<>();
    private final Set<String> unresolved = new TreeSet<>();
    private PrintWriter report;
    private boolean skipImported;

    private void count(String k) { stats.merge(k, 1, Integer::sum); }

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        skipImported = a.length > 2 && "skip-imported".equals(a[2]);
        report = new PrintWriter(new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8"));
        buildIndex();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(a[0]), "UTF-8"))) {
            List<String> cols = parseCsv(r.readLine());
            for (String line; (line = r.readLine()) != null; ) {
                List<String> f = parseCsv(line);
                Map<String, String> row = new HashMap<>();
                for (int i = 0; i < cols.size(); i++) row.put(cols.get(i), i < f.size() ? f.get(i) : "");
                try { apply(row); }
                catch (Exception e) { report.println("FAIL " + row.get("address") + " " + row.get("name") + ": " + e); count("fail"); }
            }
        }
        report.println("# unresolved types (pointer -> void*): " + unresolved);
        for (Map.Entry<String, Integer> e : stats.entrySet()) report.println("# " + e.getKey() + " = " + e.getValue());
        report.close();
        println("stats: " + stats + " unresolved: " + unresolved);
    }

    private void buildIndex() {
        Iterator<DataType> it = currentProgram.getDataTypeManager().getAllDataTypes();
        while (it.hasNext()) {
            DataType dt = it.next();
            String cat = dt.getCategoryPath().getPath();
            if (cat.startsWith("/h3types.pdb")) {
                String ns = cat.substring("/h3types.pdb".length()).replaceFirst("^/", "").replace("/", "::");
                index.put((ns.isEmpty() ? "" : ns + "::") + dt.getName(), dt);
            }
            index.putIfAbsent(dt.getName(), dt);  // global ones (_iobuf etc.); h3:: types are always qualified
        }
    }

    private DataType builtin(String t) {
        switch (t) {
            case "void": return VoidDataType.dataType;
            case "int": return IntegerDataType.dataType;
            case "unsigned int": return UnsignedIntegerDataType.dataType;
            case "char": return CharDataType.dataType;
            case "signed char": return SignedCharDataType.dataType;
            case "unsigned char": return UnsignedCharDataType.dataType;
            case "short": return ShortDataType.dataType;
            case "unsigned short": return UnsignedShortDataType.dataType;
            case "long": return LongDataType.dataType;
            case "unsigned long": return UnsignedLongDataType.dataType;
            case "__int64": return LongLongDataType.dataType;
            case "unsigned __int64": return UnsignedLongLongDataType.dataType;
            case "float": return FloatDataType.dataType;
            case "double": return DoubleDataType.dataType;
            case "bool": return BooleanDataType.dataType;
            case "wchar_t": return WideChar16DataType.dataType;
        }
        return null;
    }

    /** C++ type from a demangled MSVC name -> Ghidra type. null if the by-value type is not found. */
    private DataType resolve(String t) {
        t = t.trim().replaceAll("\\bconst\\b", "").replaceAll("\\s+", " ").trim();
        if (t.contains("(__") || t.contains("(*)(")) return new PointerDataType(VoidDataType.dataType);  // function pointer
        int depth = 0;
        java.util.regex.Matcher arr = java.util.regex.Pattern.compile("^(.*?) ?\\(\\*\\)\\[\\d+\\]$").matcher(t);
        if (arr.matches()) { t = arr.group(1).trim(); depth = 1; }
        while (t.endsWith("*") || t.endsWith("&")) { depth++; t = t.substring(0, t.length() - 1).trim(); }
        DataType base = builtin(t);
        if (base == null) base = index.get(t);
        if (base == null) {
            unresolved.add(t);
            if (depth == 0) return null;
            base = VoidDataType.dataType;
        }
        for (int i = 0; i < depth; i++) base = new PointerDataType(base);
        return base;
    }

    private void apply(Map<String, String> row) throws Exception {
        Address addr = toAddr(Long.parseLong(row.get("address").substring(2), 16));
        String name = row.get("name"), conv = row.get("convention");
        Function fn = getFunctionAt(addr);
        if (fn == null) { report.println("NOFUNC " + addr + " " + name); count("nofunc"); return; }
        if (fn.getSignatureSource() == SourceType.USER_DEFINED) { report.println("KEEP " + addr + " user-defined"); count("kept_user"); return; }
        if (skipImported && fn.getSignatureSource() == SourceType.IMPORTED) { report.println("KEEP " + addr + " imported"); count("kept_imported"); return; }

        DataType ret = resolve(row.get("ret"));
        String[] at = row.get("args").isEmpty() ? new String[0] : row.get("args").split("; ");
        String[] an = row.get("argnames").split(";", -1);
        List<DataType> types = new ArrayList<>();
        for (String s : at) types.add(resolve(s));
        if (ret == null || types.contains(null)) { report.println("UNRESOLVED " + addr + " " + name + " " + row.get("ret") + " (" + row.get("args") + ")"); count("unresolved"); return; }

        // Check against the code: callee-clean conventions pop exactly their own arguments off the stack (RET n).
        int purge = fn.getStackPurgeSize();
        int expect = expectedPurge(conv, types);
        // Returning a struct by value (not 1/2/4/8 bytes) means a hidden pointer on the stack, which the callee also pops.
        if (expect > 0 || (expect == 0 && !"__cdecl".equals(conv)))
            if (ret instanceof Composite && !Arrays.asList(1, 2, 4, 8).contains(ret.getLength())) expect += 4;
        if (purge == Function.UNKNOWN_STACK_DEPTH_CHANGE || purge == Function.INVALID_STACK_DEPTH_CHANGE) count("purge_unknown");
        else if (expect >= 0 && purge != expect) {
            // The H3API prototype contradicts the code of the RUS exe: do not apply it, analyze manually.
            report.println("PURGE_MISMATCH " + addr + " " + name + " " + conv + " ret_n=" + purge + " expected=" + expect + " (" + row.get("args") + ")");
            count("skip_purge_mismatch");
            return;
        }

        boolean thiscall = "__thiscall".equals(conv) && !types.isEmpty();
        boolean autoThis = thiscall && thisMatchesClass(fn, types.get(0));
        String mode;
        if (thiscall && !autoThis) {
            if (!applyCustomThiscall(fn, ret, types, an)) { report.println("SKIP " + addr + " " + name + " custom storage unsupported"); count("skip_custom"); return; }
            mode = "custom";
        } else {
            List<Variable> params = new ArrayList<>();
            for (int i = thiscall ? 1 : 0; i < types.size(); i++) params.add(new ParameterImpl(argName(an, i, false), types.get(i), currentProgram));
            fn.updateFunction(conv, new ReturnParameterImpl(ret, currentProgram), params,
                FunctionUpdateType.DYNAMIC_STORAGE_FORMAL_PARAMS, true, SourceType.IMPORTED);
            mode = "dynamic";
            if (thiscall) {
                // Check that Ghidra set this to our H3API type and not to an empty class placeholder.
                DataType got = fn.getParameter(0).getDataType();
                if (!sameType(got, types.get(0))) {
                    report.println("  this-type " + got.getPathName() + " != " + types.get(0).getPathName() + ", switching to custom");
                    if (!applyCustomThiscall(fn, ret, types, an)) { count("skip_custom"); return; }
                    mode = "custom_after_auto";
                }
            }
        }
        report.println("OK[" + mode + "] " + addr + " " + fn.getPrototypeString(true, false));
        count("ok_" + mode);
    }

    /** How many bytes the callee pops under the given convention; -1 = cannot be checked. */
    private static int expectedPurge(String conv, List<DataType> types) {
        int skip;
        switch (conv) {
            case "__cdecl": return 0;
            case "__stdcall": skip = 0; break;
            case "__thiscall": skip = 1; break;
            case "__fastcall": skip = 2; break;
            default: return -1;
        }
        int n = 0, regs = 0;
        for (DataType dt : types) {
            int len = Math.max(1, dt.getLength());
            // fastcall: only arguments of up to 4 bytes go into ECX/EDX; this is always the first.
            if (regs < skip && len <= 4) { regs++; continue; }
            n += (len + 3) & ~3;
        }
        return n;
    }

    private boolean thisMatchesClass(Function fn, DataType t0) {
        Namespace ns = fn.getParentNamespace();
        if (!(ns instanceof GhidraClass) || !(t0 instanceof Pointer)) return false;
        DataType pt = ((Pointer) t0).getDataType();
        return pt != null && pt.getName().equals(ns.getName());
    }

    private static boolean sameType(DataType a, DataType b) {
        if (a instanceof Pointer && b instanceof Pointer) {
            DataType x = ((Pointer) a).getDataType(), y = ((Pointer) b).getDataType();
            return x != null && y != null && x.getPathName().equals(y.getPathName());
        }
        return a.isEquivalent(b);
    }

    private String argName(String[] an, int i, boolean ecx) {
        String n = i < an.length ? an[i].trim() : "";
        // A name repeated at another position is ambiguous; keep the default name.
        for (int j = 0; j < an.length && !n.isEmpty(); j++) if (j != i && an[j].trim().equals(n)) n = "";
        if (n.isEmpty()) return ecx ? "ecx_arg" : null;
        if (n.equals("this")) return ecx ? "ecx_this" : "self";
        return n;
    }

    private static List<String> parseCsv(String line) {
        List<String> out = new ArrayList<>();
        StringBuilder cur = new StringBuilder();
        boolean q = false;
        for (int i = 0; i < line.length(); i++) {
            char c = line.charAt(i);
            if (q) { if (c == '"') { if (i + 1 < line.length() && line.charAt(i + 1) == '"') { cur.append('"'); i++; } else q = false; } else cur.append(c); }
            else if (c == '"') q = true;
            else if (c == ',') { out.add(cur.toString()); cur.setLength(0); }
            else cur.append(c);
        }
        out.add(cur.toString());
        return out;
    }

    /** __thiscall with an explicit first argument in ECX and the rest on the stack (4-byte slots, the first at offset 4). */
    private boolean applyCustomThiscall(Function fn, DataType ret, List<DataType> types, String[] an) throws Exception {
        Register ecx = currentProgram.getRegister("ECX");
        List<Variable> params = new ArrayList<>();
        params.add(new ParameterImpl(argName(an, 0, true), types.get(0), new VariableStorage(currentProgram, ecx), currentProgram));
        int off = 4;
        for (int i = 1; i < types.size(); i++) {
            DataType dt = types.get(i);
            int len = Math.max(1, dt.getLength());
            params.add(new ParameterImpl(argName(an, i, false), dt, new VariableStorage(currentProgram, off, len), currentProgram));
            off += (len + 3) & ~3;
        }
        VariableStorage rs;
        int rl = ret.getLength();
        if (ret instanceof VoidDataType) rs = VariableStorage.VOID_STORAGE;
        else if (ret instanceof AbstractFloatDataType) return false;
        else if (rl == 1) rs = new VariableStorage(currentProgram, currentProgram.getRegister("AL"));
        else if (rl == 2) rs = new VariableStorage(currentProgram, currentProgram.getRegister("AX"));
        else if (rl == 4) rs = new VariableStorage(currentProgram, currentProgram.getRegister("EAX"));
        else if (rl == 8) rs = new VariableStorage(currentProgram, currentProgram.getRegister("EDX"), currentProgram.getRegister("EAX"));
        else return false;
        fn.updateFunction("__thiscall", new ReturnParameterImpl(ret, rs, currentProgram), params,
            FunctionUpdateType.CUSTOM_STORAGE, true, SourceType.IMPORTED);
        return true;
    }
}
