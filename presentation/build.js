// 딱밤 측정기 최종 발표 자료 (2쪽) — node presentation/build.js
const path = require("path");
const fs = require("fs");
const pptxgen = require("pptxgenjs");
const { applyTheme } = require(process.env.PPTX_SKILL + "/scripts/apply_theme.js");

const OUT = path.join(__dirname, "딱밤측정기_최종발표.pptx");
const FONT = "맑은 고딕";
const THEME = {
  name: "Flick Meter",
  headFontFace: FONT,
  bodyFontFace: FONT,
  colors: {
    dk1: "1E1F24", lt1: "FFFFFF", dk2: "2A2C33", lt2: "C8CBD0",
    accent1: "FFB020", accent2: "5CD68B", accent3: "6FA8FF", accent4: "FF6B6B",
    accent5: "9AA0A6", accent6: "3A3D46", hlink: "6FA8FF", folHlink: "C8CBD0",
  },
};

const pres = new pptxgen();
pres.layout = "LAYOUT_16x9"; // 10 x 5.625
pres.title = "딱밤 측정기 최종 발표";
pres.author = "김규태";
pres.theme = { headFontFace: FONT, bodyFontFace: FONT };
const C = pres.SchemeColor;
const BG = C.text1, CARD = C.text2, WHITE = C.background1, MUTED = C.background2;
const AMBER = C.accent1, MINT = C.accent2, BLUE = C.accent3, RED = C.accent4, GRAY = C.accent5;

pres.defineSlideMaster({
  title: "TITLE_ONLY_DARK",
  background: { color: BG },
  objects: [
    { placeholder: { options: { name: "title", type: "title", x: 0.5, y: 0.3, w: 9, h: 0.6,
        fontSize: 30, bold: true, color: WHITE, valign: "middle", align: "left", margin: 0 }, text: "" } },
    { text: { text: "딱밤 측정기 · 2022920006 김규태 · 마이크로프로세서설계및실습",
        options: { x: 0.5, y: 5.25, w: 7, h: 0.25, fontSize: 9, color: GRAY, margin: 0 } } },
  ],
  slideNumber: { x: 9.1, y: 5.25, w: 0.4, h: 0.25, fontSize: 9, color: GRAY, align: "right" },
});

// 번호 원 (두 쪽에 반복되는 모티프)
function badge(slide, n, x, y, d = 0.42, fill = AMBER) {
  slide.addShape(pres.shapes.OVAL, { x, y, w: d, h: d, fill: { color: fill }, line: { type: "none" },
    objectName: "badge " + n });
  slide.addText(String(n), { x, y, w: d, h: d, fontSize: 15, bold: true, color: BG, align: "center",
    valign: "middle", margin: 0, isTextBox: true });
}

// 블록 다이어그램 상자
function box(slide, x, y, w, h, title, sub, opt = {}) {
  slide.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y, w, h, rectRadius: 0.08,
    fill: { color: opt.fill || CARD }, line: { color: opt.line || C.accent6, width: opt.lw || 1 },
    objectName: "box " + title });
  slide.addText([
    { text: title, options: { fontSize: opt.ts || 12, bold: true, color: opt.tc || WHITE, breakLine: !!sub } },
    ...(sub ? [{ text: sub, options: { fontSize: 9, color: MUTED } }] : []),
  ], { x, y, w, h, align: "center", valign: "middle", margin: 0.03, isTextBox: true });
}

function arrow(slide, x1, y1, x2, y2) {
  slide.addShape(pres.shapes.LINE, { x: Math.min(x1, x2), y: Math.min(y1, y2),
    w: Math.abs(x2 - x1) || 0.001, h: Math.abs(y2 - y1) || 0.001,
    flipV: y2 < y1, line: { color: GRAY, width: 1.25, endArrowType: "triangle" } });
}

// ---------------------------------------------------------------- 1쪽: 주제와 구현
pres.addSection({ title: "소개" });
{
  const s = pres.addSlide({ masterName: "TITLE_ONLY_DARK", sectionTitle: "소개" });
  s.addText([
    { text: "딱밤 측정기 ", options: { color: WHITE } },
    { text: "Flick Power Meter", options: { color: AMBER, fontSize: 22 } },
  ], { placeholder: "title" });
  s.addText("손가락으로 타깃 판을 튕기면, 판이 젖혀진 각도를 재서 0~999점으로 보여 준다",
    { x: 0.5, y: 0.92, w: 9, h: 0.35, fontSize: 14, color: MUTED, margin: 0, isTextBox: true });

  // 왼쪽: 어떻게 재나
  s.addText("어떻게 재나", { x: 0.5, y: 1.5, w: 4, h: 0.35, fontSize: 16, bold: true, color: AMBER,
    margin: 0, isTextBox: true });
  const steps = [
    ["딱밤", "경첩에 매단 아크릴 판이 뒤로 젖혀짐"],
    ["자이로 1kHz", "MPU-6050이 1ms마다 회전 속도를 잼 (FIFO)"],
    ["각도 → 점수", "최고점까지 돈 각도로 0~999점, 등급 5단계"],
  ];
  steps.forEach(([h, d], i) => {
    const y = 2.0 + i * 0.78;
    badge(s, i + 1, 0.5, y + 0.04);
    s.addText([
      { text: h, options: { fontSize: 15, bold: true, color: WHITE, breakLine: true } },
      { text: d, options: { fontSize: 12, color: MUTED } },
    ], { x: 1.05, y, w: 3.4, h: 0.62, valign: "top", margin: 0, isTextBox: true });
  });

  // 오른쪽: 시스템 구성
  s.addText("시스템 구성", { x: 4.9, y: 1.5, w: 4.6, h: 0.35, fontSize: 16, bold: true, color: AMBER,
    margin: 0, isTextBox: true });
  const top = 2.0;
  box(s, 4.9, top, 1.25, 0.62, "MPU-6050", "판 뒷면 · 자이로", { line: BLUE, lw: 1.5 });
  box(s, 4.9, top + 0.95, 1.25, 0.62, "레벨 변환", "3.3V ↔ 5V");
  box(s, 4.9, top + 1.9, 1.25, 0.62, "SW1 · SW2", "시작 · 대전 · 복귀");
  box(s, 6.6, top, 1.4, 2.52, "ATmega128", "JKIT-128-1\n\nFIFO 1kHz 측정\n상태 흐름\nEEPROM 최고 기록",
    { line: AMBER, lw: 2, ts: 13 });
  const outs = [["FND · LED", "점수 · 게이지"], ["I2C LCD", "판정 문구"], ["부저", "효과음"], ["PC 랭킹", "UART · Python"]];
  outs.forEach(([t, d], i) => box(s, 8.4, top + i * 0.645, 1.1, 0.55, t, d, { ts: 11 }));
  arrow(s, 5.525, top + 0.62, 5.525, top + 0.95);              // MPU → 레벨
  arrow(s, 6.15, top + 1.26, 6.6, top + 1.26);                 // 레벨 → MCU (I2C)
  arrow(s, 6.15, top + 2.21, 6.6, top + 2.21);                 // SW → MCU
  outs.forEach((_, i) => arrow(s, 8.0, top + i * 0.645 + 0.275, 8.4, top + i * 0.645 + 0.275));
  s.addText("I2C", { x: 6.13, y: top + 0.98, w: 0.5, h: 0.25, fontSize: 9, color: GRAY, align: "center",
    margin: 0, isTextBox: true });

  // 아래: 구현 현황 숫자
  const stats = [["6 / 6", "필수 기능", AMBER], ["3 / 3", "추가 기능", MINT], ["+5", "PC 게임 모드 · 칭호", BLUE]];
  stats.forEach(([n, l, col], i) => {
    const x = 0.5 + i * 3.05;
    s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y: 4.6, w: 2.85, h: 0.55, rectRadius: 0.08,
      fill: { color: CARD }, line: { type: "none" }, objectName: "stat " + l });
    s.addText([
      { text: n + "  ", options: { fontSize: 20, bold: true, color: col } },
      { text: l, options: { fontSize: 13, color: WHITE } },
    ], { x: x + 0.15, y: 4.6, w: 2.6, h: 0.55, valign: "middle", margin: 0, isTextBox: true });
  });

  s.addNotes(
    "안녕하세요, 딱밤 측정기를 만든 김규태입니다.\n" +
    "손가락으로 판을 튕기면 그 세기를 0~999점으로 보여 주는 장치입니다. " +
    "판이 경첩을 축으로 젖혀지면 판 뒤의 MPU-6050 자이로가 1ms마다 회전 속도를 재고, " +
    "판이 최고점에 닿을 때까지 돈 각도를 점수로 바꿉니다.\n" +
    "키트의 FND·LED에 점수와 게이지가, I2C LCD에 판정 문구가 나오고, 결과는 UART로 PC 랭킹 화면에 보냅니다. " +
    "계획서의 필수 기능 6개와 추가 기능 3개(판정 문구, 2인 대전, PC 랭킹)를 모두 구현했습니다.");
}

// ---------------------------------------------------------------- 2쪽: 결과와 시연
pres.addSection({ title: "결과와 시연" });
{
  const s = pres.addSlide({ masterName: "TITLE_ONLY_DARK", sectionTitle: "결과와 시연" });
  s.addText("구현 결과와 시연", { placeholder: "title" });

  // 왼쪽: 실측 그래프
  const seg = JSON.parse(fs.readFileSync(path.join(__dirname, "hit005.json"), "utf8"));
  const labels = seg.map(([t]) => String(t));
  s.addChart(pres.charts.LINE, [
    { name: "판의 회전 속도 (°/s)", labels, values: seg.map(([, v]) => v) },
    { name: "센서 한계 2000°/s", labels, values: seg.map(() => 2000) },
  ], {
    x: 0.4, y: 1.05, w: 5.0, h: 2.6, objectName: "gyro trace chart",
    showTitle: true, title: "세게 친 딱밤 1회 실측 (경첩 축, 1ms 샘플)", titleFontSize: 12,
    titleColor: "FFFFFF", titleFontFace: "+mn-lt",
    chartColors: ["FFB020", "FF6B6B"], lineSize: 2, lineDataSymbol: "none",
    showLegend: true, legendPos: "b", legendFontSize: 10, legendColor: "C8CBD0", legendFontFace: "+mn-lt",
    catAxisTitle: "타격 후 시간 (ms)", showCatAxisTitle: true, catAxisTitleFontSize: 10, catAxisTitleColor: "9AA0A6",
    catAxisLabelColor: "9AA0A6", catAxisLabelFontSize: 9, catAxisLabelFrequency: 10, catAxisLabelFontFace: "+mn-lt",
    catAxisLineShow: false,
    valAxisLabelColor: "9AA0A6", valAxisLabelFontSize: 9, valAxisLabelFontFace: "+mn-lt",
    valAxisMinVal: -800, valAxisMaxVal: 2400, valAxisMajorUnit: 800,
    valGridLine: { color: "3A3D46", size: 0.5 }, catGridLine: { style: "none" },
  });
  s.addText([
    { text: "센 딱밤은 2000°/s에서 최대 25ms 막혀 ", options: { color: WHITE } },
    { text: "구분 불가", options: { color: RED, bold: true, breakLine: true } },
    { text: "→ ", options: { color: WHITE } },
    { text: "판이 젖혀진 각도", options: { color: AMBER, bold: true } },
    { text: "로 점수 (29° → 293점, 86° → 857점)", options: { color: WHITE } },
  ], { x: 0.5, y: 3.8, w: 5.0, h: 0.62, fontSize: 13, margin: 0, valign: "top", isTextBox: true });
  s.addText("그 밖의 변경: 1ms 샘플링은 MPU FIFO로, LCD 문구는 영어로",
    { x: 0.5, y: 4.62, w: 5.0, h: 0.3, fontSize: 10, color: GRAY, margin: 0, valign: "top", isTextBox: true });

  // 오른쪽: 시연 순서
  s.addText("시연 순서", { x: 5.85, y: 1.1, w: 3.65, h: 0.35, fontSize: 16, bold: true, color: AMBER,
    margin: 0, isTextBox: true });
  const demo = [
    ["혼자 도전", "SW1 → 카운트다운 → 딱밤\nFND 점수 · LED 게이지 · LCD 문구"],
    ["2인 대전", "SW2 → 번갈아 3번씩, 합계로 승패"],
    ["PC 랭킹 · 게임", "목표 점수 맞추기 · 똑같이 N번\n점점 세게 · 칭호 10종"],
    ["최고 기록", "EEPROM 저장, 전원을 꺼도 유지"],
  ];
  demo.forEach(([h, d], i) => {
    const y = 1.6 + i * 0.86;
    badge(s, i + 1, 5.85, y + 0.03, 0.4, i === 2 ? MINT : AMBER);
    s.addText([
      { text: h, options: { fontSize: 14, bold: true, color: WHITE, breakLine: true } },
      { text: d, options: { fontSize: 11, color: MUTED } },
    ], { x: 6.4, y, w: 3.1, h: 0.78, valign: "top", margin: 0, isTextBox: true });
  });

  s.addNotes(
    "처음 계획은 판의 최대 각속도로 점수를 매기는 것이었습니다. 그런데 데이터 수집 모드로 1ms 단위 실측을 해 보니, " +
    "세게 친 딱밤은 자이로 측정 한계인 2000°/s에 최대 25ms 동안 붙어 있어서 세기를 구분할 수 없었습니다. " +
    "대신 판이 최고점까지 돈 각도는 30°에서 86°까지 세기 순서와 잘 맞아서, 이것을 점수로 바꿨습니다.\n" +
    "또 I2C 100kHz에서는 3축을 1ms 안에 읽을 수 없어서, MPU 내부 FIFO에 1kHz로 쌓아 두고 한꺼번에 읽었습니다.\n" +
    "이제 시연하겠습니다. (1) 혼자 도전 (2) 2인 대전 (3) PC 랭킹 화면에서 목표 점수 맞추기 (4) 최고 기록 유지 순서로 보여 드리겠습니다.");
}

(async () => {
  await pres.writeFile({ fileName: OUT });
  await applyTheme(OUT, THEME);
  console.log("wrote", OUT);
})();
