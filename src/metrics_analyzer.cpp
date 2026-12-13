/*
C++ Source Code Metrics Analyzer 
Description:  This program analyzes C++ source files (.cpp, .h, .hpp) to compute development metrics including line counts, function estimations, and lexical token analysis.
*/
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>   

using namespace std;
namespace fs = std::filesystem;

// Config: stores runtime options parsed from command-line arguments.
// The inputPath defaults to a local folder named "test_files" (relative to the working directory).
struct Config {
    fs::path inputPath = fs::path("test-files");
    bool recursive = false;              // If true, includes subdirectories during file discovery.
    bool showPerFile = false;            // If true, prints a per-file summary table.
    bool consoleOutput = true;           // If false, suppresses console output (useful for export-only runs).
    optional<fs::path> csvPath;          // When set, exports per-file results to CSV.
    optional<fs::path> txtPath;          // When set, exports the console report to a text file.
};

// Metrics: aggregates counts computed during analysis.
// The structure is designed to support both per-file metrics and whole-run summary metrics.
struct Metrics {
    uint64_t totalLines = 0;
    uint64_t blankLines = 0;
    uint64_t commentLines = 0;
    uint64_t codeLines = 0;

    // FunctionCount is heuristic-based (intended for approximate reporting, not compiler-grade parsing).
    uint64_t functionCount = 0;

    // ControlKeywordCount is used as a basic proxy for structural complexity
    // by counting control-flow related keywords (e.g., if/for/while/switch/try/catch).
    uint64_t controlKeywordCount = 0;

    // Lexical token counts computed during simple tokenisation of non-comment code.
    uint64_t keywordCount = 0;
    uint64_t identifierCount = 0;
    uint64_t numericLiteralCount = 0;
    uint64_t stringLiteralCount = 0;
    uint64_t charLiteralCount = 0;

    // Merges another Metrics object into this one (useful for constructing summary totals).
    void merge(const Metrics& other) noexcept {
        totalLines += other.totalLines;
        blankLines += other.blankLines;
        commentLines += other.commentLines;
        codeLines += other.codeLines;

        functionCount += other.functionCount;
        controlKeywordCount += other.controlKeywordCount;

        keywordCount += other.keywordCount;
        identifierCount += other.identifierCount;
        numericLiteralCount += other.numericLiteralCount;
        stringLiteralCount += other.stringLiteralCount;
        charLiteralCount += other.charLiteralCount;
    }

    // Returns the percentage of non-blank, non-comment lines, relative to total lines.
    double codeDensityPercent() const noexcept {
        if (totalLines == 0) return 0.0;
        return (static_cast<double>(codeLines) * 100.0) / static_cast<double>(totalLines);
    }
};

// Tokenizer: lightweight lexical analysis
// This component performs simple tokenisation on a line of code that has already had comments removed.
// It counts identifiers, keywords, and literal tokens without attempting full syntactic correctness.
class Tokenizer {
public:
    // Scans a code-only line and updates token counters.
    // The method excludes tokens inside string/character literals to reduce false positives.
    void analyzeCodeLine(string_view code,
        uint64_t& outKeywords,
        uint64_t& outIdentifiers,
        uint64_t& outNumLits,
        uint64_t& outStrLits,
        uint64_t& outCharLits,
        uint64_t& outControlKw) const
    {
        outKeywords = outIdentifiers = 0;
        outNumLits = outStrLits = outCharLits = 0;
        outControlKw = 0;

        size_t i = 0;
        while (i < code.size()) {
            char c = code[i];

            // Skip whitespace to locate the next token candidate.
            if (isSpace(c)) {
                ++i;
                continue;
            }

            // String literal handling: counts one literal per opening quote.
            // The scanner advances to the closing quote while respecting basic escape sequences.
            if (c == '"') {
                ++outStrLits;
                ++i;
                while (i < code.size()) {
                    if (code[i] == '\\' && i + 1 < code.size()) {
                        i += 2;
                        continue;
                    }
                    if (code[i] == '"') {
                        ++i;
                        break;
                    }
                    ++i;
                }
                continue;
            }

            // Character literal handling: counts one literal per opening apostrophe.
            // Similar to string scanning, this advances to the closing apostrophe.
            if (c == '\'') {
                ++outCharLits;
                ++i;
                while (i < code.size()) {
                    if (code[i] == '\\' && i + 1 < code.size()) {
                        i += 2;
                        continue;
                    }
                    if (code[i] == '\'') {
                        ++i;
                        break;
                    }
                    ++i;
                }
                continue;
            }

            // Numeric literal handling: counts a literal beginning with a digit.
            // This is an approximation intended to cover common formats (decimal, hex, suffixes).
            if (isDigit(c)) {
                ++outNumLits;
                ++i;
                while (i < code.size() && isNumberLike(code[i])) {
                    ++i;
                }
                continue;
            }

            // Identifier/keyword handling: scans tokens that begin with alphabetic/underscore.
            // Tokens are normalised to lowercase for case-insensitive keyword comparison.
            if (isIdentStart(c)) {
                size_t start = i++;
                while (i < code.size() && isIdentBody(code[i])) {
                    ++i;
                }

                string token;
                token.reserve(i - start);
                for (size_t k = start; k < i; ++k) {
                    token.push_back(static_cast<char>(tolower(static_cast<unsigned char>(code[k]))));
                }

                if (cppKeywords.find(token) != cppKeywords.end()) {
                    ++outKeywords;
                    if (controlKeywords.find(token) != controlKeywords.end()) {
                        ++outControlKw;
                    }
                }
                else {
                    ++outIdentifiers;
                }
                continue;
            }

            // For punctuation/operators, no counters are updated.
            ++i;
        }
    }

    // Used by the Analyzer to avoid counting control statements as functions.
    bool isControlKeyword(string_view word) const {
        string w;
        w.reserve(word.size());
        for (char ch : word) {
            w.push_back(static_cast<char>(tolower(static_cast<unsigned char>(ch))));
        }
        return controlKeywords.find(w) != controlKeywords.end();
    }

private:
    static bool isSpace(char c) {
        return isspace(static_cast<unsigned char>(c)) != 0;
    }

    static bool isDigit(char c) {
        return isdigit(static_cast<unsigned char>(c)) != 0;
    }

    static bool isIdentStart(char c) {
        unsigned char uc = static_cast<unsigned char>(c);
        return isalpha(uc) != 0 || c == '_';
    }

    static bool isIdentBody(char c) {
        unsigned char uc = static_cast<unsigned char>(c);
        return isalnum(uc) != 0 || c == '_';
    }

    static bool isNumberLike(char c) {
        unsigned char uc = static_cast<unsigned char>(c);
        return isalnum(uc) != 0 || c == '_' || c == '.';
    }

    // Keyword set is used to distinguish keywords from identifiers.
    const unordered_set<string> cppKeywords = {
        "alignas","alignof","and","and_eq","asm","auto","bitand","bitor","bool","break",
        "case","catch","char","char8_t","char16_t","char32_t","class","compl","concept",
        "const","consteval","constexpr","constinit","const_cast","continue","co_await",
        "co_return","co_yield","decltype","default","delete","do","double","dynamic_cast",
        "else","enum","explicit","export","extern","false","float","for","friend","goto",
        "if","inline","int","long","mutable","namespace","new","noexcept","not","not_eq",
        "nullptr","operator","or","or_eq","private","protected","public","register",
        "reinterpret_cast","requires","return","short","signed","sizeof","static","static_assert",
        "static_cast","struct","switch","template","this","thread_local","throw","true","try",
        "typedef","typeid","typename","union","unsigned","using","virtual","void","volatile",
        "wchar_t","while","xor","xor_eq"
    };

    // Control-flow related keywords are counted separately for control structure usage reporting.
    const unordered_set<string> controlKeywords = {
        "if","else","for","while","do","switch","case","try","catch","throw",
        "break","continue","return","goto"
    };
};

// Analyzer: file collection and metric computation
// This component is responsible for discovering input files and computing Metrics for each file.
class Analyzer {
public:
    // Collects C++-like source files from a file path or directory path.
    // If recursive is enabled, subdirectories are also scanned.
    vector<fs::path> collectFiles(const Config& cfg) const {
        vector<fs::path> files;

        if (!fs::exists(cfg.inputPath)) {
            throw runtime_error("Input path does not exist: " + cfg.inputPath.string());
        }

        if (fs::is_regular_file(cfg.inputPath)) {
            if (isCppLike(cfg.inputPath)) {
                files.push_back(cfg.inputPath);
            }
            return files;
        }

        if (!fs::is_directory(cfg.inputPath)) {
            throw runtime_error("Input path is neither a file nor a directory.");
        }

        if (cfg.recursive) {
            for (const auto& entry : fs::recursive_directory_iterator(cfg.inputPath)) {
                if (entry.is_regular_file() && isCppLike(entry.path())) {
                    files.push_back(entry.path());
                }
            }
        }
        else {
            for (const auto& entry : fs::directory_iterator(cfg.inputPath)) {
                if (entry.is_regular_file() && isCppLike(entry.path())) {
                    files.push_back(entry.path());
                }
            }
        }

        return files;
    }

    // Analyses all files and returns a mapping from file path to computed metrics.
    // Errors are reported to stderr and do not stop analysis of the remaining files.
    map<fs::path, Metrics> analyzeFiles(const vector<fs::path>& files) const {
        map<fs::path, Metrics> out;

        for (const auto& f : files) {
            try {
                out[f] = analyzeFile(f);
            }
            catch (const exception& e) {
                cerr << "Warning: Skipping " << f.string() << " (" << e.what() << ")\n";
            }
        }

        return out;
    }

private:
    Tokenizer tokenizer;

    // Filters files based on common C++ source/header extensions.
    static bool isCppLike(const fs::path& p) {
        string ext = p.extension().string();
        return ext == ".cpp" || ext == ".cc" || ext == ".cxx" ||
            ext == ".h" || ext == ".hpp" || ext == ".hh";
    }

    // Checks whether a line is whitespace-only.
    static bool isBlankLine(string_view s) {
        return s.find_first_not_of(" \t\n\r\f\v") == string_view::npos;
    }

    // Removes comment text from the input line and writes the remaining code into outCode.
    // The inBlock state tracks whether the parser is currently inside a /* */ block comment.
    // The return value indicates whether the original line contained any comment content.
    static bool stripComments(string_view line, bool& inBlock, string& outCode) {
        outCode.clear();
        bool hadComment = false;

        size_t i = 0;
        while (i < line.size()) {
            if (inBlock) {
                hadComment = true;
                size_t end = line.find("*/", i);
                if (end == string_view::npos) {
                    return true;
                }
                inBlock = false;
                i = end + 2;
                continue;
            }

            if (i + 1 < line.size() && line[i] == '/' && line[i + 1] == '/') {
                hadComment = true;
                break;
            }

            if (i + 1 < line.size() && line[i] == '/' && line[i + 1] == '*') {
                hadComment = true;
                inBlock = true;
                i += 2;
                continue;
            }

            outCode.push_back(line[i]);
            ++i;
        }

        return hadComment;
    }

    // Extracts the first identifier-like token from a line.
    // This is used to differentiate function definitions from control statements.
    string firstToken(string_view codeOnlyLine) const {
        size_t start = codeOnlyLine.find_first_not_of(" \t");
        if (start == string_view::npos) return "";

        size_t end = start;
        while (end < codeOnlyLine.size()) {
            char c = codeOnlyLine[end];
            unsigned char uc = static_cast<unsigned char>(c);
            if (!(isalnum(uc) || c == '_')) break;
            ++end;
        }

        return string(codeOnlyLine.substr(start, end - start));
    }

    // Heuristic function definition detection:
    // counts lines that resemble definitions such as "type name(...) { ...".
    // Declarations ending with ';' are excluded, as are control statements such as "if (...) {".
    bool isLikelyFunctionDefinition(string_view codeOnlyLine) const {
        size_t open = codeOnlyLine.find('(');
        if (open == string_view::npos) return false;

        size_t close = codeOnlyLine.find(')', open);
        if (close == string_view::npos) return false;

        size_t brace = codeOnlyLine.find('{', close);
        if (brace == string_view::npos) return false;

        size_t semi = codeOnlyLine.find(';', close);
        if (semi != string_view::npos) return false;

        string tok = firstToken(codeOnlyLine);
        if (!tok.empty() && tokenizer.isControlKeyword(tok)) return false;

        return true;
    }

    // Analyses a single file and returns computed metrics.
    // File input uses std::ifstream, which provides deterministic cleanup via RAII.
    Metrics analyzeFile(const fs::path& file) const {
        ifstream in(file);
        if (!in.is_open()) {
            throw runtime_error("Cannot open file: " + file.string());
        }

        Metrics m;
        string line;
        bool inBlockComment = false;

        while (getline(in, line)) {
            ++m.totalLines;

            if (isBlankLine(line)) {
                ++m.blankLines;
                continue;
            }

            string codeOnly;
            bool hadComment = stripComments(line, inBlockComment, codeOnly);

            // A line is treated as a comment line if it contains any comment segment.
            if (hadComment) {
                ++m.commentLines;
            }

            if (isBlankLine(codeOnly)) {
                continue;
            }

            ++m.codeLines;

            if (isLikelyFunctionDefinition(codeOnly)) {
                ++m.functionCount;
            }

            uint64_t kw = 0, id = 0, num = 0, str = 0, chr = 0, ctrl = 0;
            tokenizer.analyzeCodeLine(codeOnly, kw, id, num, str, chr, ctrl);

            m.keywordCount += kw;
            m.identifierCount += id;
            m.numericLiteralCount += num;
            m.stringLiteralCount += str;
            m.charLiteralCount += chr;
            m.controlKeywordCount += ctrl;
        }

        return m;
    }
};

// ReportWriter: console and export formats
// This component formats summary data consistently across console output and export files.
class ReportWriter {
public:
    // Builds a human-readable report string that can be printed or exported as text.
    string buildReport(const Metrics& summary,
        const map<fs::path, Metrics>& perFile,
        bool showPerFile) const
    {
        ostringstream out;

        out << "Summary\n";
        out << "  Total lines         : " << summary.totalLines << "\n";
        out << "  Code lines          : " << summary.codeLines << "\n";
        out << "  Comment lines       : " << summary.commentLines << "\n";
        out << "  Blank lines         : " << summary.blankLines << "\n";
        out << "  Functions (est.)    : " << summary.functionCount << "\n";
        out << "  Control keywords    : " << summary.controlKeywordCount << "\n";
        out << "  Keywords (total)    : " << summary.keywordCount << "\n";
        out << "  Identifiers (est.)  : " << summary.identifierCount << "\n";
        out << "  Literals (numeric)  : " << summary.numericLiteralCount << "\n";
        out << "  Literals (string)   : " << summary.stringLiteralCount << "\n";
        out << "  Literals (char)     : " << summary.charLiteralCount << "\n";

        out << fixed << setprecision(1);
        out << "  Code density (est.) : " << summary.codeDensityPercent() << "%\n";

        if (!showPerFile) return out.str();

        out << "\nPer-file results\n";
        out << "  File                                   Lines  Code  Comm  Blank  Func  Ctrl\n";
        out << "  ---------------------------------------------------------------------------\n";

        for (const auto& [path, m] : perFile) {
            string name = path.filename().string();
            if (name.size() > 38) name = name.substr(0, 35) + "...";

            out << "  " << left << setw(38) << name
                << right << setw(6) << m.totalLines
                << setw(6) << m.codeLines
                << setw(6) << m.commentLines
                << setw(7) << m.blankLines
                << setw(6) << m.functionCount
                << setw(6) << m.controlKeywordCount
                << "\n";
        }

        return out.str();
    }

    // Writes the report text to a plain text file.
    void writeTextFile(const fs::path& outPath, const string& reportText) const {
        ofstream out(outPath);
        if (!out.is_open()) {
            throw ios_base::failure("Cannot open text file for writing: " + outPath.string());
        }
        out << reportText;
    }

    // Writes per-file metrics to CSV for external inspection or spreadsheet analysis.
    void writeCsv(const fs::path& outPath, const map<fs::path, Metrics>& perFile) const {
        ofstream out(outPath);
        if (!out.is_open()) {
            throw ios_base::failure("Cannot open CSV file for writing: " + outPath.string());
        }

        out << "File,TotalLines,CodeLines,CommentLines,BlankLines,FunctionCount,"
            "ControlKeywordCount,KeywordCount,IdentifierCount,"
            "NumericLiteralCount,StringLiteralCount,CharLiteralCount\n";

        for (const auto& [path, m] : perFile) {
            out << '"' << path.string() << '"' << ","
                << m.totalLines << ","
                << m.codeLines << ","
                << m.commentLines << ","
                << m.blankLines << ","
                << m.functionCount << ","
                << m.controlKeywordCount << ","
                << m.keywordCount << ","
                << m.identifierCount << ","
                << m.numericLiteralCount << ","
                << m.stringLiteralCount << ","
                << m.charLiteralCount << "\n";
        }
    }
};

static string usage(const string& exe) {
    return
        "Usage: " + exe + " [input-path] [options]\n"
        "If input-path is omitted, the default input is ./test_files.\n"
        "Options:\n"
        "  -r, --recursive           Scan directories recursively\n"
        "  --per-file                Show per-file metrics in output\n"
        "  --csv <file>              Export results to CSV\n"
        "  --txt <file>              Export results to plain text report\n"
        "  --no-console              Suppress console output\n"
        "  -h, --help                Show help\n";
}

// Parses CLI arguments.
// The first non-option argument (if present) is treated as the input path.
// The remaining flags control recursion, reporting detail, and export output.
static Config parseCommandLine(int argc, char* argv[]) {
    Config cfg;

    int i = 1;

    if (argc >= 2) {
        string first = argv[1];

        if (first == "-h" || first == "--help") {
            throw invalid_argument(usage(argv[0]));
        }

        if (!first.empty() && first[0] != '-') {
            cfg.inputPath = fs::path(argv[1]);
            i = 2;
        }
    }

    for (; i < argc; ++i) {
        string arg = argv[i];

        if (arg == "-r" || arg == "--recursive") {
            cfg.recursive = true;
        }
        else if (arg == "--per-file") {
            cfg.showPerFile = true;
        }
        else if (arg == "--csv") {
            if (i + 1 >= argc) throw invalid_argument("--csv requires a filename.\n" + usage(argv[0]));
            cfg.csvPath = fs::path(argv[++i]);
        }
        else if (arg == "--txt") {
            if (i + 1 >= argc) throw invalid_argument("--txt requires a filename.\n" + usage(argv[0]));
            cfg.txtPath = fs::path(argv[++i]);
        }
        else if (arg == "--no-console") {
            cfg.consoleOutput = false;
        }
        else if (arg == "-h" || arg == "--help") {
            throw invalid_argument(usage(argv[0]));
        }
        else {
            throw invalid_argument("Unknown option: " + arg + "\n" + usage(argv[0]));
        }
    }

    return cfg;
}

int main(int argc, char* argv[]) {
    try {
        Config cfg = parseCommandLine(argc, argv);

        if (!fs::exists(cfg.inputPath)) {
            cerr << "Error: Input path does not exist: " << cfg.inputPath.string() << "\n";
            cerr << "Expected: a file path or a directory path.\n";
            return 1;
        }

        Analyzer analyzer;
        vector<fs::path> files = analyzer.collectFiles(cfg);

        if (files.empty()) {
            if (cfg.consoleOutput) {
                cout << "No matching C++ source files were found at: " << cfg.inputPath.string() << "\n";
            }
            return 0;
        }

        if (cfg.consoleOutput) {
            cout << "Input: " << cfg.inputPath.string() << "\n";
            cout << "Found " << files.size() << " file(s) to analyze.\n\n";
        }

        map<fs::path, Metrics> perFile = analyzer.analyzeFiles(files);

        Metrics summary;
        for (const auto& [path, m] : perFile) {
            summary.merge(m);
        }

        ReportWriter writer;
        string reportText = writer.buildReport(summary, perFile, cfg.showPerFile);

        if (cfg.consoleOutput) {
            cout << reportText;
        }

        if (cfg.txtPath.has_value()) {
            writer.writeTextFile(*cfg.txtPath, reportText);
            if (cfg.consoleOutput) cout << "\nText report written to: " << cfg.txtPath->string() << "\n";
        }

        if (cfg.csvPath.has_value()) {
            writer.writeCsv(*cfg.csvPath, perFile);
            if (cfg.consoleOutput) cout << "CSV written to: " << cfg.csvPath->string() << "\n";
        }

        return 0;
    }
    catch (const invalid_argument& e) {
        cerr << e.what() << "\n";
        return 1;
    }
    catch (const exception& e) {
        cerr << "Fatal error: " << e.what() << "\n";
        return 1;
    }
}