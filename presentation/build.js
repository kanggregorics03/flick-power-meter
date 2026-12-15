// 딱밤 측정기 최종 발표 자료 (2쪽, 흰 배경·검은 글씨·이미지)
//   python presentation/make_chart.py   (그래프 이미지)
//   node presentation/build.js
const path = require("path");
const pptxgen = require("pptxgenjs");
const { applyTheme } = require(process.env.PPTX_SKILL + "/scripts/apply_theme.js");

const OUT = path.join(__dirname, "딱밤측정기_최종발표.pptx");
const IMG = (f) => path.join(__dirname, "media", f);
const FONT = "맑은 고딕";
const THEME = {
  name: "Plain",
  headFontFace: FONT,
  bodyFontFace: FONT,
  colors: {
    dk1: "000000", lt1: "FFFFFF", dk2: "333333", lt2: "F2F2F2",
    accent1: "404040", accent2: "7F7F7F", accent3: "A6A6A6", accent4: "595959",
    accent5: "BFBFBF", accent6: "262626", hlink: "0563C1", folHlink: "954F72",
  },
};

const pres = new pptxgen();
pres.layout = "LAYOUT_16x9"; // 10 x 5.625
pres.title = "딱밤 측정기 최종 발표";
pres.author = "김규태";
pres.theme = { headFontFace: FONT, bodyFontFace: FONT };
const C = pres.SchemeColor;
const BLACK = C.text1, DARK = C.text2;

pres.defineSlideMaster({
  title: "PLAIN",
  background: { color: C.background1 },
  objects: [
    { placeholder: { options: { name: "title", type: "title", x: 0.5, y: 0.3, w: 9, h: 0.6,
        fontSize: 26, bold: true, color: BLACK, align: "left", valign: "middle", margin: 0 }, text: "" } },
  ],
  slideNumber: { x: 9.1, y: 5.25, w: 0.4, h: 0.25, fontSize: 9, color: DARK, align: "right" },
});

function bullets(slide, items, opt) {
  slide.addText(items.map((t, i) => ({
    text: t, options: { bullet: opt.numbered ? { type: "number", indent: 16 } : { indent: 14 }, breakLine: i < items.length - 1 },
  })), { fontSize: 14, color: BLACK, margin: 0, valign: "top", paraSpaceAfter: 6, isTextBox: true, ...opt.box });
}

function caption(slide, text, x, y, w) {
  slide.addText(text, { x, y, w, h: 0.25, fontSize: 10, color: DARK, align: "center", margin: 0, isTextBox: true });
}

// ---------------------------------------------------------------- 1쪽
pres.addSection({ title: "소개" });
{
  const s = pres.addSlide({ masterName: "PLAIN", sectionTitle: "소개" });
  s.addText("딱밤 측정기 (Flick Power Meter)", { placeholder: "title" });
  s.addText("2022920006 김규태", { x: 0.5, y: 0.9, w: 4, h: 0.3, fontSize: 13, color: DARK, margin: 0, isTextBox: true });

  bullets(s, [
    "딱밤 세기를 0~999점으로 재는 장치",
    "경첩에 매단 판 뒤에 MPU-6050 부착",
    "판의 회전 속도를 1ms마다 측정",
    "판이 젖혀진 각도로 점수, 등급 5단계",
    "결과: FND, LED, LCD, PC 랭킹",
    "필수 6개, 추가 3개 기능 모두 구현",
  ], { box: { x: 0.5, y: 1.45, w: 3.9, h: 3.7 } });

  // 블록 다이어그램 (제안서 그림, 아래쪽 범례 글자는 잘라냄)
  const bw = 5.0, bh = bw * 1170 / 2600;
  s.addImage({ path: IMG("block_diagram.png"), x: 4.6, y: 1.35, w: bw, h: bh, altText: "시스템 블록 다이어그램" });

  // 주요 부품 사진
  const pw = 1.5, ph = 1.125, py = 3.85;
  [["kit.jpg", "JKIT-128-1"], ["mpu6050.jpg", "MPU-6050 (GY-521)"], ["lcd.jpg", "I2C 1602 LCD"]]
    .forEach(([f, c], i) => {
      const x = 4.6 + i * 1.75;
      s.addImage({ path: IMG(f), x, y: py, w: pw, h: ph, altText: c });
      caption(s, c, x - 0.1, py + ph + 0.02, pw + 0.2);
    });

  s.addNotes(
    "딱밤 측정기를 만든 김규태입니다. 손가락으로 판을 튕기면 그 세기를 0~999점으로 보여 주는 장치입니다.\n" +
    "경첩에 매단 아크릴 판 뒤에 MPU-6050 자이로를 붙였고, 판이 젖혀질 때 회전 속도를 1ms마다 읽어 " +
    "판이 최고점까지 돈 각도를 점수로 바꿉니다. MPU-6050은 레벨 변환 모듈을 거쳐 키트의 I2C에 연결했고, " +
    "LCD도 같은 버스에 붙였습니다.\n" +
    "점수는 FND, LED 게이지, LCD 판정 문구로 보여 주고, UART로 PC 랭킹 화면에 보냅니다. " +
    "계획한 필수 기능과 추가 기능을 모두 구현했습니다.");
}

// ---------------------------------------------------------------- 2쪽
pres.addSection({ title: "결과와 시연" });
{
  const s = pres.addSlide({ masterName: "PLAIN", sectionTitle: "결과와 시연" });
  s.addText("구현 결과 및 시연", { placeholder: "title" });

  // 왼쪽: 실측 그래프
  const cw = 4.2, ch = cw * 3.6 / 6.4;
  s.addImage({ path: IMG("chart.png"), x: 0.4, y: 1.1, w: cw, h: ch, altText: "세게 친 딱밤 1회의 경첩 축 각속도 실측" });
  caption(s, "세게 친 딱밤 1회 실측 (경첩 축, 1ms 간격)", 0.4, 1.1 + ch + 0.02, cw);
  bullets(s, [
    "세게 치면 센서 한계(2000°/s)에 걸림",
    "최대 각속도 대신 젖혀진 각도로 점수",
    "1ms 측정은 MPU 내부 FIFO 사용",
  ], { box: { x: 0.5, y: 3.9, w: 4.4, h: 1.25 } });

  // 오른쪽: PC 화면과 시연 순서
  const aw = 3.9, ah = aw * 874 / 1600;
  s.addImage({ path: IMG("ranking_app.png"), x: 5.3, y: 1.1, w: aw, h: ah, altText: "PC 랭킹 화면" });
  caption(s, "PC 화면 (Python): 점수, 등급, 랭킹", 5.3, 1.1 + ah + 0.02, aw);
  s.addText("시연 순서", { x: 5.3, y: 3.6, w: 4.2, h: 0.3, fontSize: 14, bold: true, color: BLACK, margin: 0, isTextBox: true });
  bullets(s, [
    "혼자 도전: SW1, 카운트다운 후 딱밤",
    "2인 대전: SW2, 3번씩 번갈아",
    "PC: 랜덤 이름, 목표 점수 맞추기",
    "최고 기록: 전원을 꺼도 유지",
  ], { numbered: true, box: { x: 5.3, y: 3.95, w: 3.8, h: 1.25, paraSpaceAfter: 2 } });

  s.addNotes(
    "처음에는 판의 최대 각속도로 점수를 매기려 했습니다. 그런데 1ms 단위로 실측해 보니 세게 친 딱밤은 " +
    "자이로 측정 한계인 2000°/s에 최대 25ms 동안 붙어 있어서 세기를 구분할 수 없었습니다. " +
    "대신 판이 최고점까지 돈 각도는 세기 순서와 잘 맞아서, 이것을 점수로 바꿨습니다.\n" +
    "I2C 100kHz에서는 3축을 1ms 안에 읽을 수 없어서, MPU 내부 FIFO에 1kHz로 쌓아 두고 한꺼번에 읽었습니다.\n" +
    "PC 화면은 Python으로 만들었고, 도전자에게 랜덤 이름을 붙여 점수와 등급(형편 없다!~놀라운!)을 보여 주고 " +
    "게임 모드별 랭킹을 기록합니다.\n" +
    "이제 시연하겠습니다. 혼자 도전, 2인 대전, PC 화면의 게임 모드, 최고 기록 유지 순서로 보여 드리겠습니다.");
}

(async () => {
  await pres.writeFile({ fileName: OUT });
  await applyTheme(OUT, THEME);
  console.log("wrote", OUT);
})();
