// devsim's TMS9918A against AC6502-EMULATOR's TMS9918A goldens.
//
// Each golden is a moment of a real program on the emulator's TMS9918A: its
// VRAM, its registers, the frame as palette indices and the name table as text.
// Here the VRAM and registers go into devsim's card, a frame is drawn, and every
// pixel's index must be the golden's. The goldens are the emulator's files, read
// where they are (GOLDENS), not copied.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "../../devsim/cards/TMS9918A.h"

static int checks = 0, failures = 0;

static bool readFile(const std::string &path, std::vector<uint8_t> &out) {
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) return false;
  uint8_t buf[65536];
  size_t n;
  out.clear();
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.insert(out.end(), buf, buf + n);
  fclose(f);
  return true;
}

// The eight numbers after "registers": [ in the golden's JSON.
static bool registersOf(const std::string &json, uint8_t regs[8]) {
  size_t at = json.find("\"registers\"");
  if (at == std::string::npos) return false;
  at = json.find('[', at);
  for (int i = 0; i < 8; i++) {
    while (at < json.size() && (json[at] < '0' || json[at] > '9')) at++;
    regs[i] = (uint8_t)strtoul(json.c_str() + at, nullptr, 10);
    while (at < json.size() && json[at] >= '0' && json[at] <= '9') at++;
  }
  return true;
}

// The strings of "textGrid", with anything not printable ASCII as 0.
static std::vector<std::string> textGridOf(const std::string &json) {
  std::vector<std::string> lines;
  size_t at = json.find("\"textGrid\"");
  if (at == std::string::npos) return lines;
  size_t end = json.find(']', at);
  at = json.find('[', at) + 1;
  while (true) {
    size_t open = json.find('"', at);
    if (open == std::string::npos || open > end) break;
    std::string line;
    size_t i = open + 1;
    for (; json[i] != '"'; i++) {
      unsigned char c = (unsigned char)json[i];
      if (c == '\\') {
        char e = json[++i];
        if (e == 'u') { i += 4; line += '\0'; } else line += e;
      } else if (c >= 0x80) {
        while (((unsigned char)json[i + 1] & 0xC0) == 0x80) i++;  // one UTF-8 character
        line += '\0';
      } else {
        line += (char)c;
      }
    }
    lines.push_back(line);
    at = i + 1;
  }
  return lines;
}

static void golden(const std::string &dir, const char *name, bool text) {
  std::string base = dir + "/" + name;
  std::vector<uint8_t> vram, idx, jsonBytes;
  if (!readFile(base + ".vram.bin", vram) || !readFile(base + ".idx.bin", idx) || !readFile(base + ".json", jsonBytes)) {
    printf("  FAIL  %s: golden not found\n", base.c_str());
    failures++;
    return;
  }
  std::string json(jsonBytes.begin(), jsonBytes.end());
  uint8_t regs[8];
  checks++;
  if (vram.size() != TMS_VRAM_SIZE || idx.size() != TMS_FRAME_WIDTH * TMS_FRAME_HEIGHT || !registersOf(json, regs)) {
    printf("  FAIL  %s: golden malformed\n", base.c_str());
    failures++;
    return;
  }

  TMS9918A card;
  memcpy(card.vram, vram.data(), TMS_VRAM_SIZE);
  for (int r = 0; r < 8; r++) card.setRegister((uint8_t)r, regs[r]);
  card.renderFrame();

  int wrong = 0, first = -1;
  for (int i = 0; i < TMS_FRAME_WIDTH * TMS_FRAME_HEIGHT; i++) {
    if (card.frame()[i] != idx[i]) { if (first < 0) first = i; wrong++; }
  }
  checks++;
  if (wrong) {
    failures++;
    printf("  FAIL  %s: %d pixels differ, the first at (%d, %d)\n", base.c_str(), wrong, first % TMS_FRAME_WIDTH, first / TMS_FRAME_WIDTH);
  }

  if (text) {
    std::vector<std::string> want = textGridOf(json);
    char got[24][41];
    card.textGrid(got);
    checks++;
    bool same = want.size() == 24;
    for (int row = 0; same && row < 24; row++) {
      for (size_t col = 0; col < want[row].size(); col++) {
        if (want[row][col] != '\0' && want[row][col] != got[row][col]) { same = false; break; }
      }
    }
    if (!same) {
      failures++;
      printf("  FAIL  %s: the text grid differs\n", base.c_str());
    }
  }
}

int main(int argc, char **argv) {
  std::string root = argc > 1 ? argv[1] : "";
  golden(root + "/tms9918a/bios", "ok", true);
  golden(root + "/tms9918a/bios", "screenful", true);
  golden(root + "/tms9918a/bios", "scroll", true);
  golden(root + "/tms9918a/wizardslab", "frame-60", false);
  golden(root + "/tms9918a/wizardslab", "frame-180", false);
  golden(root + "/tms9918a/wizardslab", "frame-300", false);
  golden(root + "/tms9918a/wizardslab", "frame-600", false);
  printf("video: %d checks, %d failures, against 7 TMS9918A goldens\n", checks, failures);
  return failures ? 1 : 0;
}
