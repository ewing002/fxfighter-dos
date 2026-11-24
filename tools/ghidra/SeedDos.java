// A DOS-os FIGHT.EXE lapos képének (tools/le.py, bázis 0x10000) előkészítése elemzés előtt:
//  - a Watcom regiszteres hívási konvenció (__watcall: EAX, EDX, EBX, ECX, utána verem) felvétele,
//  - függvénykezdetek magolása (seeds.txt: a verem-ellenőrző hívással kezdődő függvények és a belépési pont),
//  - az adatterület fixup-helyein mutatók létrehozása (fixups.txt: "hely cél" hexában).
// Paraméter: a seeds.txt és fixups.txt mappája.
import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.program.database.SpecExtension;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.PointerDataType;
import java.io.*;
import java.nio.file.*;
import java.util.*;

public class SeedDos extends GhidraScript {
    static final String WATCALL =
        "<prototype name=\"__watcall\" extrapop=\"unknown\" stackshift=\"4\">" +
        "<input>" +
        "<pentry minsize=\"1\" maxsize=\"4\"><register name=\"EAX\"/></pentry>" +
        "<pentry minsize=\"1\" maxsize=\"4\"><register name=\"EDX\"/></pentry>" +
        "<pentry minsize=\"1\" maxsize=\"4\"><register name=\"EBX\"/></pentry>" +
        "<pentry minsize=\"1\" maxsize=\"4\"><register name=\"ECX\"/></pentry>" +
        "<pentry minsize=\"1\" maxsize=\"500\" align=\"4\"><addr offset=\"4\" space=\"stack\"/></pentry>" +
        "</input>" +
        "<output>" +
        "<pentry minsize=\"4\" maxsize=\"10\" metatype=\"float\" extension=\"float\"><register name=\"ST0\"/></pentry>" +
        "<pentry minsize=\"1\" maxsize=\"4\"><register name=\"EAX\"/></pentry>" +
        "<pentry minsize=\"5\" maxsize=\"8\"><addr space=\"join\" piece1=\"EDX\" piece2=\"EAX\"/></pentry>" +
        "</output>" +
        "<unaffected>" +
        "<register name=\"ESP\"/><register name=\"EBP\"/><register name=\"ESI\"/><register name=\"EDI\"/>" +
        "<register name=\"EBX\"/><register name=\"ECX\"/><register name=\"EDX\"/><register name=\"DF\"/>" +
        "</unaffected>" +
        "</prototype>";

    @Override
    public void run() throws Exception {
        String dir = getScriptArgs().length > 0 ? getScriptArgs()[0] : ".";
        try {
            new SpecExtension(currentProgram).addReplaceCompilerSpecExtension(WATCALL, monitor);
            println("__watcall felvéve");
        } catch (Exception e) {
            println("__watcall NEM vehető fel: " + e);
        }
        int nf = 0, np = 0;
        for (String l : Files.readAllLines(Paths.get(dir, "seeds.txt"))) {
            l = l.trim();
            if (l.isEmpty()) continue;
            Address a = toAddr(Long.parseLong(l, 16));
            new DisassembleCommand(a, null, true).applyTo(currentProgram, monitor);
            if (getFunctionAt(a) == null && createFunction(a, null) != null) nf++;
        }
        for (String l : Files.readAllLines(Paths.get(dir, "fixups.txt"))) {
            String[] p = l.trim().split(" ");
            if (p.length < 2) continue;
            long site = Long.parseLong(p[0], 16);
            if (site < 0x90000L) continue;                  // a kódbeli helyeket az ExportDos jelöli meg
            Address a = toAddr(site);
            try {
                if (getDataAt(a) == null || !getDataAt(a).isDefined()) { createData(a, PointerDataType.dataType); np++; }
            } catch (Exception e) { /* ütközés: marad */ }
        }
        println("függvények: " + nf + ", adatmutatók: " + np);
    }
}
