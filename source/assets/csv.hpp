// Lines of cells, as a text editor or a spreadsheet writes them.
#pragma once
#include <sstream>
#include <string>
#include <vector>

#include "files.hpp"

namespace assets {

// The file's text, without the mark some programs put before it.
std::string text_of(const Bytes &file);

// Cells end at a comma, a semicolon or a tab, and may be in quotes. Empty lines and those that start with # are left out,
// and so are empty cells at the end of a line (a spreadsheet makes all lines as long).
class CsvReader {
public:
    explicit CsvReader(const Bytes &file) : in_(text_of(file)) {}

    bool next(std::vector<std::string> &cells);
    // Of the cells last read, from 1.
    int line() const { return line_; }

private:
    std::istringstream in_;
    int line_ = 0;
};

// The whole cell is a number: decimal (010 is ten) or 0x and hexadecimal.
bool csv_number(const std::string &cell, long &out);

}  // namespace assets
