from pathlib import Path
from xml.sax.saxutils import escape
from reportlab.lib import colors
from reportlab.lib.enums import TA_CENTER
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import getSampleStyleSheet, ParagraphStyle
from reportlab.lib.units import mm
from reportlab.platypus import SimpleDocTemplate, Paragraph, Spacer, Table, TableStyle, PageBreak, KeepTogether

OUT = Path('docs/module-reports')
OUT.mkdir(parents=True, exist_ok=True)
NAVY = colors.HexColor('#103A5C')
TEAL = colors.HexColor('#138A9E')
PALE = colors.HexColor('#EDF5F7')
GRAY = colors.HexColor('#536471')

styles = getSampleStyleSheet()
styles.add(ParagraphStyle(name='CoverTitle', parent=styles['Title'], fontName='Helvetica-Bold', fontSize=26, leading=31, textColor=NAVY, alignment=TA_CENTER, spaceAfter=8))
styles.add(ParagraphStyle(name='CoverSub', parent=styles['Normal'], fontSize=13, leading=18, textColor=GRAY, alignment=TA_CENTER, spaceAfter=8))
styles.add(ParagraphStyle(name='H1x', parent=styles['Heading1'], fontName='Helvetica-Bold', fontSize=16, leading=20, textColor=NAVY, spaceBefore=10, spaceAfter=7))
styles.add(ParagraphStyle(name='H2x', parent=styles['Heading2'], fontName='Helvetica-Bold', fontSize=11, leading=14, textColor=TEAL, spaceBefore=7, spaceAfter=4))
styles.add(ParagraphStyle(name='Bodyx', parent=styles['BodyText'], fontName='Helvetica', fontSize=9.4, leading=13.2, textColor=colors.HexColor('#17212B'), spaceAfter=6))
styles.add(ParagraphStyle(name='Smallx', parent=styles['BodyText'], fontName='Helvetica', fontSize=8, leading=10.5, textColor=GRAY, spaceAfter=4))
styles.add(ParagraphStyle(name='Cellx', parent=styles['BodyText'], fontName='Helvetica', fontSize=8, leading=10.5, textColor=colors.HexColor('#17212B')))
styles.add(ParagraphStyle(name='CellHeadx', parent=styles['BodyText'], fontName='Helvetica-Bold', fontSize=8, leading=10, textColor=colors.white))

modules = {
'parser': {
 'title':'Parser', 'purpose':'Reads ISCAS bench text and returns a validated Circuit or actionable diagnostics.',
 'responsibilities':['Recognizes INPUT and OUTPUT declarations and supported combinational gate assignments.','Handles comments, whitespace, line endings, aliases, case folding, numeric and bracketed net names, and forward references.','Separates line-level syntax checks from whole-netlist semantic checks to reduce misleading cascaded diagnostics.','Offers check_text for accumulated diagnostics, parse_text for in-memory parsing, and parse_file for file input.'],
 'api':[('check_text(text)','Returns ParseResult: a circuit on success, otherwise ordered ParseError entries.'),('parse_text(text)','Returns Circuit; throws BenchError for syntax or semantic errors.'),('parse_file(path)','Reads a file; throws IoError for file access failures and BenchError for invalid netlists.')],
 'flow':['Read and normalize each line; ignore comments and blank lines.','Validate syntax, gate names, arity, duplicate declarations and unsupported sequential elements (E01-E04, E08, E10).','If line checks pass, resolve references, outputs and graph cycles (E05-E07, E09).','Build the circuit graph and derive topology/levels.'],
 'example':'Input: INPUT(a), OUTPUT(y), y = AND(a, missing). Expected: no Circuit; E05 identifies the undefined fanin at line 3; semantic exit code is 3.',
 'limits':'The accepted language is the supported combinational ISCAS bench subset. DFF is rejected (E10); this is not a Verilog parser.',
 'checks':'39', 'tests':[
 ('Valid formats and forward references','Mixed-case BUF, inline comments, CRLF, bracketed and numeric net names, UTF-8 BOM.','One valid Circuit; aliases normalize to supported gate kinds and declared PI/PO counts are preserved.'),
 ('Diagnostics E01-E10','Ten malformed or semantically invalid short netlists, including unknown gate, malformed call, arity, duplicate driver, missing net/output, cycle, duplicate declaration, absent OUTPUT, and DFF.','Expected diagnostic code and line; parser vs semantic exit code is checked.'),
 ('Error APIs','Invalid text passed to check_text and parse_text.','check_text returns errors without a Circuit; parse_text throws BenchError with first diagnostic and exit code.'),
 ('ISCAS c17 reference','benchmarks/iscas85/c17.bench.','5 PIs, 2 POs, 6 gates, 11 nets, 17 lines, depth 3.') ]
},
'circuit': {
 'title':'Circuit', 'purpose':'Stores the parsed netlist as a combinational graph and computes connectivity and structural metrics.',
 'responsibilities':['Assigns stable net IDs: primary inputs first, then gate outputs in definition order.','Stores net names/types, ordered fanins, gate-pin fanouts, PI/PO lists and source line numbers.','Uses Kahn topological sorting to derive evaluation order and logic levels; reports residual nodes when a cycle exists.','Counts branches and lines, gate types and produces a stable summary.'],
 'api':[('Circuit(...)','Builds graph indexes and derived data from names, gate kinds, fanins, PI/PO IDs and source lines.'),('levelize(fanin)','Returns topological order, per-net levels, and leftover nodes if cyclic.'),('fanout_count(net), num_branches(), num_lines()','Counts gate-pin destinations and a primary-output tap as a separate endpoint.'),('gate_type_counts(), summary()','Returns supported gate counts and a formatted structural summary.')],
 'flow':['Receive validated netlist vectors from the parser.','Build name-to-ID lookup and reverse fanout lists while preserving pin indices.','Levelize the DAG and compute depth.','Expose metrics to simulation, fault modeling and reports.'],
 'example':'Input: INPUT(a), INPUT(b), OUTPUT(y), y = AND(a,b). Expected: a and b are level 0, y is level 1, fanout pins are (y,0) and (y,1), depth is 1.',
 'limits':'The model represents combinational circuits. Sequential state is not modeled. The Circuit is intended to be immutable after construction.',
 'checks':'39', 'tests':[
 ('Fanin/fanout and levelization','One AND gate driven by two primary inputs.','Preserved fanin order, pin-indexed fanouts, PO flag, topo order [a,b,y], levels 0/0/1 and depth 1.'),
 ('Branch counting and PO tap','Input a drives two gate pins and is also declared as an output.','PO tap contributes one destination; expected 3 branch lines for a and 8 total lines in the test graph.'),
 ('Repeated fanin pins','y = AND(a,a).','Two distinct fanout entries and two branch destinations are retained.'),
 ('Forward reference topology','x = NOT(y) appears before y = NOT(a).','Topological order places y before x; computed depth is 2.'),
 ('Gate counts and summary','One each of AND, OR, NOT, NAND, NOR, XOR, XNOR and BUFF.','Counts each gate type once; expected 10 nets and 24 lines including branches.') ]
},
'sim': {
 'title':'Simulation', 'purpose':'Evaluates many input patterns in parallel using packed 64-bit words, with 2-state, 3-state and 5-state logic.',
 'responsibilities':['simulate2 evaluates binary 0/1 patterns using one bit per pattern lane.','simulate3 adds an X mask for unknown values.','simulate5 encodes 0, 1, X, D and DBar with three bit planes; D/DBar represent disagreement between good and faulty rails.','Evaluates nets in topological order and exposes net-major result accessors.','Validates dimensions, PI order, masks and unused high bits in the final packed word.'],
 'api':[('simulate2(circuit,count,input_words)','PI-major packed binary patterns; up to 64 patterns per word.'),('simulate3(circuit,count,value_words,x_words)','PI-major value and X masks; X lanes must have value bit clear.'),('simulate5(circuit,count,input_values)','One Logic5 value per PI/pattern; internally propagates good/faulty rails.'),('PackedSimulation*.value(...)','Reads a particular net/pattern lane; 2-state, 3-state or 5-state value.')],
 'flow':['Pack inputs in primary-input order.','Evaluate each gate for each packed word following Circuit::topo.','Propagate value and unknown/fault-effect planes according to gate semantics.','Use accessors to decode per-pattern output values.'],
 'example':'For a 2-input AND and binary patterns 00, 01, 10, 11, packed output lanes are 0, 0, 0, 1. A single final word may contain fewer than 64 patterns; unused high bits must be zero.',
 'limits':'PackedSimulation5 encodes the five-valued fault effects for a single simulated faulty rail pair; fault-site insertion is handled by faultsim.',
 'checks':'1,809', 'tests':[
 ('Two-state gate truth tables','All supported gate kinds with binary input combinations.','Packed results match each gate truth table.'),
 ('c17 exhaustive binary vectors','All 32 assignments to c17 primary inputs.','Simulated outputs match reference behavior for every input vector.'),
 ('Word boundaries','Pattern batches spanning the 64-lane boundary.','Correct indexing and no contamination from unused high bits.'),
 ('Three-state propagation','0, 1 and X values across gate kinds and c17 comparisons.','Unknown propagation matches expected three-state logic.'),
 ('Validation','Malformed buffer lengths, PI input dimensions and invalid masks.','Invalid input is rejected.'),
 ('Five-state exhaustive truth tables','All 125 combinations of three five-valued inputs over each gate kind, plus D/DBar propagation.','All gate semantics and good/faulty rail relationships match the oracle.') ]
},
'faults': {
 'title':'Fault Model', 'purpose':'Enumerates single stuck-at fault sites on circuit stems and branches, with optional structural-equivalence collapsing.',
 'responsibilities':['Creates one stem line for every net.','Creates separate gate-input branch lines when a net has multiple destinations; a PO tap counts as an endpoint.','Creates SA0 and SA1 candidates for every modeled line.','Can retain all faults or collapse only supported equivalent faults into classes with representatives.','Provides lookup tables for stems, gate input pins and primary-output branches.'],
 'api':[('build_fault_model(circuit, mode)','Returns line inventory, raw and collapsed candidates, equivalence classes and lookup tables.'),('FaultLine','Identifies stem, gate branch or PO branch and its net/pin location.'),('StuckAtFault','Identifies a line and stuck value SA0 or SA1.'),('CollapseMode::None / StructuralEquivalence','Selects complete enumeration or supported structural equivalence classes.')],
 'flow':['Read Circuit fanout and PO information.','Enumerate stem lines and required branch lines deterministically.','Generate both stuck values per line.','Apply only valid structural equivalence rules when requested.'],
 'example':'c17 has 11 nets plus 6 extra branch destinations, for 17 modeled lines. Uncollapsed mode yields 34 single stuck-at faults; structural-equivalence mode yields 22 candidates in the recorded reference case.',
 'limits':'Equivalence collapse is structural, not general functional equivalence. The uncollapsed mode should be used when full candidate coverage is needed.',
 'checks':'49', 'tests':[
 ('Simple stem enumeration','Small circuit with single fanout.','One stem per net; two stuck values per line.'),
 ('Fanout and PO branches','A source feeds multiple gate pins and a PO tap.','Distinct destination branches including the output tap.'),
 ('Repeated source pins','Same source appears on two pins of one gate.','Two pin-specific branch locations are retained.'),
 ('Collapse modes and c17','c17 benchmark with both collapse modes.','17 lines, 34 uncollapsed faults, 22 collapsed representatives.'),
 ('Gate equivalence rules','Representative gate types and input polarity structures.','Only the documented supported structural equivalences are merged; remaining candidates stay distinct.') ]
},
'faultsim': {
 'title':'Fault Simulation', 'purpose':'Simulates explicit stuck-at faults against packed patterns and records detection, with optional fault dropping.',
 'responsibilities':['Uses the packed binary simulation layout and evaluates up to 64 patterns per word.','Injects faults at stems, gate input branches or primary-output branches.','Records detection status, first detecting pattern and detecting pattern indices.','Fault dropping skips already-detected faults in subsequent words; no-drop evaluates every fault for every word.','Returns pattern, detection and fault-word evaluation counts.'],
 'api':[('simulate_faults(circuit,model,faults,count,input_words,dropping)','Returns ordered FaultDetection entries and aggregate metrics.'),('FaultDetection','Contains fault, detected flag, first detecting index and recorded pattern indices.'),('FaultSimulationResult','Contains pattern count, detected/undetected totals and fault-word evaluations.')],
 'flow':['Simulate good-circuit outputs for a batch of patterns.','For each requested fault, apply the stuck value at its specific site and propagate the faulty effect.','Compare faulty outputs to good outputs at primary outputs.','Record the first detection and optionally skip that fault in later batches.'],
 'example':'Test input: c17, 32 binary patterns and all 34 uncollapsed faults. Expected detection table is compared against an independent scalar oracle; each fault’s detection and first pattern must agree.',
 'limits':'Detection is measured at declared primary outputs. With fault dropping enabled, only the first detecting 64-pattern batch is recorded in detecting_patterns, as documented by the API.',
 'checks':'158', 'tests':[
 ('Injection location','Stem, gate branch and PO branch faults on small circuits.','Each injected fault changes only its modeled site and is detected at expected outputs.'),
 ('Gate-kind cross-check','All supported gate kinds compared with good simulation.','Faulty and good outputs match the expected stuck-at effect.'),
 ('c17 scalar oracle','All 34 c17 faults over the test pattern set.','Detection table agrees with independent scalar computation.'),
 ('Dropping vs no-drop','Same faults/patterns with the two modes.','Detection totals agree; dropping reduces later fault-word evaluations and records only first detecting batch.'),
 ('Validation and empty batches','Invalid fault/model references, malformed input data and zero patterns.','Bad inputs are rejected; empty batch is handled without spurious detections.') ]
},
'atpg': {
 'title':'ATPG', 'purpose':'Generates primary-input test patterns for single stuck-at faults, classifies undetectable or aborted searches, and compacts vectors.',
 'responsibilities':['Uses deterministic random patterns as an initial coverage phase.','Uses PODEM-style guided PI decisions with backtracking to activate and propagate each fault effect.','Distinguishes Detected, Undetectable (proven) and Aborted (search limit reached).','Fills X values with zero or seeded random values.','Uses fault dropping and compacts patterns, then verifies generated vectors through fault simulation.'],
 'api':[('generate_tests(circuit,model,faults,options)','Returns per-fault status, PI cubes, backtracks and vector sets.'),('AtpgOptions','Seed, random pattern count, backtrack limit, wall-clock budget, X-fill mode and fault-dropping choice.'),('AtpgResult','Includes patterns before and after compaction, random usage, counts and whether the time limit expired.'),('AtpgStatus','Detected, Undetectable or Aborted; an abort is not a redundancy proof.')],
 'flow':['Generate seeded random patterns if configured and detect covered faults.','For each remaining target fault, perform guided activation/propagation search over PI assignments.','Return a PI cube or proven-undetectable result; stop with Aborted when the backtrack budget is exhausted.','Fill unspecified inputs, compact vector set and verify detections.'],
 'example':'Recorded deterministic c17 run: no random patterns, seed 7, backtrack limit 5000 and zero X-fill. The uncollapsed 34-fault set is detected with 7 compacted patterns.',
 'limits':'A backtrack or wall-clock limit can produce Aborted, which means inconclusive. The 60-second default deadline covers random generation, guided search, vector verification and compaction. Results depend on options; reproducibility requires recording seed and limits, and a timeout can stop a run before all faults are classified.',
 'checks':'162', 'tests':[
 ('Detection and compaction','Small circuits with known detectable faults.','Generated vectors detect targets; compacted vectors preserve coverage.'),
 ('Redundancy proof vs abort','One structurally redundant fault and one search with an intentionally small backtrack limit.','The first is Undetectable only after exhaustive proof; the limited search reports Aborted.'),
 ('c17 deterministic run','c17 with seed 7, zero random patterns, limit 5000 and zero X-fill.','Repeat runs agree; generated test set detects the reference fault set and compacts to 7 patterns.'),
 ('Vector verification','Generated PI vectors passed through fault simulation.','Final detections agree with independent fault simulation; collateral detections are included in coverage.') ]
}
}

def P(text, style='Bodyx'):
    return Paragraph(text, styles[style])

def footer(canvas, doc):
    canvas.saveState()
    w, h = A4
    canvas.setStrokeColor(TEAL); canvas.setLineWidth(0.7); canvas.line(18*mm, 15*mm, w-18*mm, 15*mm)
    canvas.setFont('Helvetica', 8); canvas.setFillColor(GRAY)
    canvas.drawString(18*mm, 10*mm, 'FaTA-G | CSE324 (UG2023) | Team 4')
    canvas.drawRightString(w-18*mm, 10*mm, f'Page {doc.page}')
    canvas.restoreState()

def make_table(rows, widths):
    cells=[]
    for r, row in enumerate(rows):
        cells.append([P(escape(str(v)), 'CellHeadx' if r == 0 else 'Cellx') for v in row])
    t=Table(cells, colWidths=widths, repeatRows=1, hAlign='LEFT')
    t.setStyle(TableStyle([
        ('BACKGROUND',(0,0),(-1,0),NAVY),('TEXTCOLOR',(0,0),(-1,0),colors.white),
        ('BACKGROUND',(0,1),(-1,-1),colors.white),('ROWBACKGROUNDS',(0,1),(-1,-1),[colors.white,PALE]),
        ('GRID',(0,0),(-1,-1),0.35,colors.HexColor('#CAD6DC')),
        ('VALIGN',(0,0),(-1,-1),'TOP'),('LEFTPADDING',(0,0),(-1,-1),6),
        ('RIGHTPADDING',(0,0),(-1,-1),6),('TOPPADDING',(0,0),(-1,-1),5),('BOTTOMPADDING',(0,0),(-1,-1),5),
    ]))
    return t

def cover(title, kind):
    return [Spacer(1, 38*mm), P('FaTA-G | CSE324 (UG2023)', 'CoverSub'),
            P(title, 'CoverTitle'), P(kind, 'CoverSub'), Spacer(1, 6*mm),
            Table([['Ain Shams University | Faculty of Engineering'],['Algorithms for Electronic Design Automation'],['Team 4']], colWidths=[155*mm], style=TableStyle([
                ('BACKGROUND',(0,0),(-1,-1),PALE),('TEXTCOLOR',(0,0),(-1,-1),NAVY),('FONTNAME',(0,0),(-1,-1),'Helvetica'),
                ('FONTSIZE',(0,0),(-1,-1),10),('ALIGN',(0,0),(-1,-1),'CENTER'),('TOPPADDING',(0,0),(-1,-1),8),('BOTTOMPADDING',(0,0),(-1,-1),8),('BOX',(0,0),(-1,-1),0.7,TEAL)])),
            Spacer(1, 35*mm), P('Prepared for the FaTA-G course project', 'CoverSub'), PageBreak()]

def build_guide(key, m):
    story=cover(m['title'], 'Module Guide')
    story += [P('1. Purpose', 'H1x'), P(escape(m['purpose'])), P('2. Responsibilities', 'H1x')]
    story += [P('&bull; '+escape(x)) for x in m['responsibilities']]
    story += [P('3. Public interface', 'H1x'), make_table([['API / type','Role']]+m['api'], [48*mm,112*mm]), P('4. Processing flow', 'H1x')]
    story += [P(f'{i+1}. {escape(x)}') for i,x in enumerate(m['flow'])]
    story += [P('5. Example', 'H1x'), P(escape(m['example'])), P('6. Scope and limitations', 'H1x'), P(escape(m['limits'])), Spacer(1,5*mm), P('Related implementation: src/'+key+'/. Related tests: tests/'+key+'_tests.cpp.', 'Smallx')]
    path=OUT/f'{key}_guide.pdf'
    SimpleDocTemplate(str(path),pagesize=A4,rightMargin=22*mm,leftMargin=22*mm,topMargin=19*mm,bottomMargin=22*mm,title=f'FaTA-G {m["title"]} Module Guide',author='Team 4').build(story,onFirstPage=footer,onLaterPages=footer)

def build_test(key,m):
    story=cover(m['title'], 'Test Report')
    story += [P('1. Test purpose', 'H1x'), P('This report documents the test scenarios, their inputs, expected outputs and the previously recorded results for this module.'),
              P('2. Test inventory', 'H1x'), make_table([['Test','Input / method','Expected output / result']]+m['tests'], [36*mm,60*mm,64*mm]),
              P('3. Recorded result', 'H1x'), P(f'The previously recorded suite result is <b>PASS: {m["checks"]} checks</b>. This is a historical result from the earlier test run; the suite was not rerun during report recovery because the installed Windows MinGW compiler fails at process startup with an Illegal System DLL Relocation error.'),
              P('The 60-second wall-clock budget was added after those recorded runs. The historical check count does not cover timeout behavior.' if key == 'atpg' else ''),
              P('The Date line and grouped-total validation were updated after this suite result was recorded; the historical count does not cover those changes.' if key == 'report' else ''),
              P('4. How to reproduce', 'H1x'), P('From the repository root, follow the C++17 build command for this module in tests/README.md, then execute the resulting build/bin executable. The test suite reads benchmarks/iscas85/c17.bench where indicated, so run it from the repository root.'),
              P('5. Interpretation', 'H1x'), P('PASS means all assertions in the test executable completed. It does not establish performance on large ISCAS85 circuits that are not included in the repository.'),
              Spacer(1,3*mm), P(f'Suite source: tests/{key}_tests.cpp. Module source: src/{key}/.', 'Smallx')]
    path=OUT/f'{key}_test_report.pdf'
    SimpleDocTemplate(str(path),pagesize=A4,rightMargin=19*mm,leftMargin=19*mm,topMargin=18*mm,bottomMargin=22*mm,title=f'FaTA-G {m["title"]} Test Report',author='Team 4').build(story,onFirstPage=footer,onLaterPages=footer)

for key, data in modules.items():
    build_guide(key,data)
    build_test(key,data)
print(f'Created {len(modules)*2} PDFs in {OUT.resolve()}')
