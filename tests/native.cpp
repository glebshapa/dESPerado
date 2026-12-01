#include "../firmware/common/pn532_frame.h"
#include "../firmware/desperado_os/include/net_export.h"

#include <cassert>
#include <vector>

static std::vector<uint8_t> tagFrame(uint8_t uidLength) {
  const uint8_t payload = 8 + uidLength;
  std::vector<uint8_t> frame{1, 0, 0, 0xff, payload, uint8_t(-payload),
                             0xd5, 0x4b, 1, 1, 0, 0x44, 0, uidLength};
  for (uint8_t i = 0; i < uidLength; ++i) frame.push_back(4 + i);
  uint8_t checksum = 0;
  for (size_t i = 6; i < frame.size(); ++i) checksum += frame[i];
  frame.push_back(uint8_t(-checksum));
  frame.push_back(0);
  return frame;
}

int main() {
  assert(netExport::html("Кафе <&\"'") == "Кафе &lt;&amp;&quot;&#39;");
  assert(netExport::csv("Lab,\"2\"") == "\"Lab,\"\"2\"\"\"");
  assert(netExport::csv("\t=2+2") == "\"' =2+2\"");
  assert(netExport::csv(" network") == "\" network\"");
  assert(netExport::url("/Wi-Fi/A&B +.html") == "%2FWi-Fi%2FA%26B%20%2B.html");
  assert(netExport::visibleFileName("мой отчет.html"));
  assert(!netExport::visibleFileName(".hidden"));
  assert(!netExport::visibleFileName("folder/file.txt"));
  assert(!netExport::visibleFileName("folder\\file.txt"));
  assert(!netExport::visibleFileName(std::string("file\0name", 9)));

  for (uint8_t length : {4, 7, 10}) {
    auto frame = tagFrame(length);
    Pn532Tag tag;
    assert(parsePn532Tag(frame.data(), frame.size(), tag));
    assert(tag.length == length && tag.uid[0] == 4 && tag.uid[length - 1] == length + 3);
    assert(!parsePn532Tag(frame.data(), frame.size() - 1, tag));
    frame.back() = 1;
    assert(!parsePn532Tag(frame.data(), frame.size(), tag));
  }
  auto unsupported = tagFrame(5);
  Pn532Tag tag;
  assert(!parsePn532Tag(unsupported.data(), unsupported.size(), tag));
}
