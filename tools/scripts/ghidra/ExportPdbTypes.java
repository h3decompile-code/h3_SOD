// Applies a PDB (types only, MEMBERS_ONLY) to the CURRENT program and exports the given types to JSON.
// Run it on a temporary project (-deleteProject): the main database is not touched.
// Arguments: <pdb> <out.json> <type path relative to the h3 category, e.g. H3OracleDlg or
//             NH3Campaign/NCampaignType/eCampaignType | @file with a list>...
// Structs, unions (fields) and enums (values) are exported.
// Category paths "/<pdb name>/..." in the export are normalized to "/h3types.pdb/...", as in the main database.
import ghidra.app.script.GhidraScript;
import ghidra.app.util.bin.format.pdb2.pdbreader.*;
import ghidra.app.util.importer.MessageLog;
import ghidra.app.util.pdb.pdbapplicator.*;
import ghidra.program.model.data.*;
import java.io.*;
import java.util.*;

public class ExportPdbTypes extends GhidraScript {
    private String pdbRoot;

    @Override
    public void run() throws Exception {
        String[] a = getScriptArgs();
        File pdbFile = new File(a[0]);
        pdbRoot = "/" + pdbFile.getName();
        DataTypeManager dtm = currentProgram.getDataTypeManager();
        PdbApplicatorOptions ao = new PdbApplicatorOptions();
        ao.setProcessingControl(PdbApplicatorControl.DATA_TYPES_ONLY);
        try (AbstractPdb pdb = PdbParser.parse(pdbFile, new PdbReaderOptions(), monitor)) {
            pdb.deserialize();
            new DefaultPdbApplicator(pdb, currentProgram, dtm, currentProgram.getImageBase(), ao, monitor, new MessageLog()).applyNoAnalysisState();
        }
        Set<String> want = new LinkedHashSet<>();
        for (String s : Arrays.asList(a).subList(2, a.length)) {
            // @file is a list, one per line (template names with <> cannot be passed through cmd).
            if (s.startsWith("@")) { for (String l : java.nio.file.Files.readAllLines(new File(s.substring(1)).toPath())) if (!l.trim().isEmpty()) want.add(l.trim()); }
            else want.add(s);
        }
        List<DataType> all = new ArrayList<>();
        dtm.getAllDataTypes(all);
        String h3 = pdbRoot + "/h3/";
        StringBuilder sb = new StringBuilder("[\n");
        boolean first = true;
        int n = 0;
        for (DataType dt : all) {
            String rel = dt.getPathName().startsWith(h3) ? dt.getPathName().substring(h3.length()) : null;
            if (rel == null || !want.contains(rel)) continue;
            n++;
            if (!first) sb.append(",\n");
            first = false;
            sb.append("{\"path\":").append(js(norm(dt.getPathName()))).append(",\"len\":").append(dt.getLength());
            if (dt instanceof ghidra.program.model.data.Enum) {
                ghidra.program.model.data.Enum en = (ghidra.program.model.data.Enum) dt;
                sb.append(",\"kind\":\"enum\",\"values\":[");
                String[] names = en.getNames();
                for (int i = 0; i < names.length; i++)
                    sb.append(i > 0 ? "," : "").append('[').append(js(names[i])).append(',').append(en.getValue(names[i])).append(']');
                sb.append("]}");
                continue;
            }
            if (!(dt instanceof Composite)) { sb.append(",\"kind\":\"other\"}"); continue; }
            sb.append(",\"kind\":\"").append(dt instanceof Union ? "union" : "struct").append("\",\"comps\":[");
            boolean fc = true;
            for (DataTypeComponent c : ((Composite) dt).getDefinedComponents()) {
                if (!fc) sb.append(',');
                fc = false;
                sb.append("{\"off\":").append(c.getOffset()).append(",\"len\":").append(c.getLength())
                  .append(",\"name\":").append(js(c.getFieldName() == null ? "" : c.getFieldName()))
                  .append(",\"bitfield\":").append(c.isBitFieldComponent())
                  .append(",\"type\":").append(desc(c.getDataType())).append('}');
            }
            sb.append("]}");
        }
        sb.append("\n]\n");
        try (Writer w = new OutputStreamWriter(new FileOutputStream(a[1]), "UTF-8")) { w.write(sb.toString()); }
        println("exported " + n + " of " + want.size() + " requested types");
    }

    private String desc(DataType dt) {
        if (dt instanceof Pointer) {
            DataType to = ((Pointer) dt).getDataType();
            return "{\"k\":\"ptr\",\"to\":" + (to == null ? "null" : desc(to)) + "}";
        }
        if (dt instanceof Array) {
            Array ar = (Array) dt;
            return "{\"k\":\"arr\",\"n\":" + ar.getNumElements() + ",\"elen\":" + ar.getElementLength() + ",\"el\":" + desc(ar.getDataType()) + "}";
        }
        return "{\"k\":\"path\",\"p\":" + js(norm(dt.getPathName())) + ",\"len\":" + dt.getLength() + "}";
    }

    private String norm(String p) { return p.startsWith(pdbRoot + "/") ? "/h3types.pdb" + p.substring(pdbRoot.length()) : p; }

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
