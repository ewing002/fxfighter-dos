// A DOS-os FIGHT.EXE dekompilálása fájlba (elemzés után):
//  - a kódbeli fixup-helyekre hivatkozást tesz (fixups.txt), hogy a dekompiler címként lássa őket,
//  - minden függvény hívási konvencióját __watcall-ra állítja (ha a SeedDos fel tudta venni),
//  - names.txt ("cím név" soronként, ha van) szerint átnevezi a függvényeket és címkéket,
//  - kiírja a C-szerű kódot (fight_dos_decomp.c) és a disassemblyt (fight_dos_asm.txt).
// Paraméter: a munkamappa (fixups.txt, names.txt; ide kerül a kimenet).
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class ExportDos extends GhidraScript {
    @Override
    public void run() throws Exception {
        String dir = getScriptArgs().length > 0 ? getScriptArgs()[0] : ".";
        Listing ls = currentProgram.getListing();
        ReferenceManager rm = currentProgram.getReferenceManager();
        int nr = 0;
        for (String l : Files.readAllLines(Paths.get(dir, "fixups.txt"))) {
            String[] p = l.trim().split(" ");
            if (p.length < 2) continue;
            long site = Long.parseLong(p[0], 16), tgt = Long.parseLong(p[1], 16);
            if (site >= 0x90000L) continue;
            Instruction ins = ls.getInstructionContaining(toAddr(site));
            if (ins == null) continue;
            Address ta = toAddr(tgt);
            boolean has = false;
            for (Reference r : ins.getReferencesFrom()) if (r.getToAddress().equals(ta)) has = true;
            if (has) continue;
            int op = -1;
            for (int i = 0; i < ins.getNumOperands() && op < 0; i++)
                for (Object o : ins.getOpObjects(i))
                    if (o instanceof Scalar && ((Scalar) o).getUnsignedValue() == tgt) op = i;
                    else if (o instanceof Address && ((Address) o).getOffset() == tgt) op = i;
            if (op < 0) continue;
            rm.addMemoryReference(ins.getAddress(), ta, RefType.DATA, SourceType.USER_DEFINED, op);
            nr++;
        }
        println("kódbeli hivatkozások: " + nr);

        Path names = Paths.get(dir, "names.txt");
        if (Files.exists(names)) {
            int nn = 0;
            for (String l : Files.readAllLines(names)) {
                l = l.trim();
                if (l.isEmpty() || l.startsWith("#")) continue;
                String[] p = l.split("\\s+");
                if (p.length < 2) continue;
                Address a = toAddr(Long.parseLong(p[0], 16));
                try {
                    Function f = getFunctionAt(a);
                    if (f != null) f.setName(p[1], SourceType.USER_DEFINED);
                    else createLabel(a, p[1], true, SourceType.USER_DEFINED);
                    nn++;
                } catch (Exception e) { println("név: " + l + " -> " + e); }
            }
            println("nevek: " + nn);
        }

        // a Watcom verem-ellenőrzője ("push méret; call __CHK", a hívott leveszi a méretet): a dekompilerben
        // üres hívás-helyettesítés, hogy a regiszteres paraméterek ne tűnjenek el mögötte
        try {
            new ghidra.program.database.SpecExtension(currentProgram).addReplaceCompilerSpecExtension(
                "<callfixup name=\"watcom_chk\"><pcode><body><![CDATA[ESP = ESP + 4;]]></body></pcode></callfixup>", monitor);
            Function chk = getFunctionAt(toAddr(0x34c9aL));
            if (chk != null) { chk.setCallFixup("watcom_chk"); println("__CHK callfixup beállítva"); }
        } catch (Exception e) { println("callfixup: " + e); }

        boolean wat = false;
        for (ghidra.program.model.lang.PrototypeModel pm : currentProgram.getCompilerSpec().getCallingConventions())
            if (pm.getName().equals("__watcall")) wat = true;
        int n = 0, bad = 0;
        if (wat)
            for (Function f : currentProgram.getFunctionManager().getFunctions(true))
                try { f.setCallingConvention("__watcall"); } catch (Exception e) { bad++; }
        println("__watcall: " + wat + " (hiba: " + bad + ")");

        // cdecl függvények (assembly rutinok, printf-félék): a hívás után a hívó igazítja a vermet ("ADD ESP, n")
        Set<Function> cdecl = new HashSet<>();
        for (Instruction ins : ls.getInstructions(true)) {
            if (!ins.getMnemonicString().equals("CALL")) continue;
            Instruction nx = ins.getNext();
            if (nx == null || !nx.getMnemonicString().equals("ADD") || !nx.toString().startsWith("ADD ESP,0x")) continue;
            for (Reference r : ins.getReferencesFrom()) {
                if (!r.getReferenceType().isCall()) continue;
                Function f = getFunctionAt(r.getToAddress());
                if (f != null) cdecl.add(f);
            }
        }
        for (Function f : cdecl)
            try { f.setCallingConvention("__cdecl"); } catch (Exception e) { bad++; }
        println("__cdecl: " + cdecl.size());

        DecompInterface di = new DecompInterface();
        di.openProgram(currentProgram);
        PrintWriter c = new PrintWriter(new OutputStreamWriter(new FileOutputStream(dir + "/fight_dos_decomp.c"), "UTF-8"));
        PrintWriter a = new PrintWriter(new OutputStreamWriter(new FileOutputStream(dir + "/fight_dos_asm.txt"), "UTF-8"));
        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
            DecompileResults r = di.decompileFunction(f, 60, monitor);
            c.println("// ==== " + f.getName() + " @ " + f.getEntryPoint());
            if (r.decompileCompleted()) c.println(r.getDecompiledFunction().getC());
            else c.println("// decompile failed: " + r.getErrorMessage());
            a.println("==== " + f.getName() + " @ " + f.getEntryPoint());
            for (Instruction i : ls.getInstructions(f.getBody(), true)) a.println(i.getAddress() + "  " + i);
            n++;
        }
        c.close(); a.close();
        println("exportált függvények: " + n);
    }
}
