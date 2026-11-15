#pragma once
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

// Printer-independent, lossless A4 receipt pages. GDI supplies shaped Arabic
// pixels, so PDF readers do not need the shop's fonts installed.
namespace Pdf {
class Document {
public:
 bool addBgra(const std::uint8_t *pixels,int width,int height);
 bool write(std::ostream &output) const;
 bool save(const std::filesystem::path &path,std::string &error) const;
private:
 struct Page {int width,height;std::string pixels;};
 std::vector<Page> pages;
};
}
