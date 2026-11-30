#pragma once

#include <string>
#include <vector>
#include <cmath>
#include <cctype>
#include <algorithm>
#include <sstream>

namespace Engivix::UI {

// ============================================================================
// MathExpressionEvaluator
// Fast recursive-descent math expression evaluator for numeric UI widgets.
// Supports:
// - Basic arithmetic: +, -, *, /, %
// - Exponentiation: ^, **
// - Parentheses: ( )
// - Unary signs: +x, -x
// - Relative prefixes: +=x, -=x, *=x, /=x
// - Constants: pi, tau, e
// - Functions: sqrt, cbrt, abs, sin, cos, tan, rad, deg, floor, ceil, round, min, max, clamp, pow
// ============================================================================
class MathExpressionEvaluator {
public:
    static bool Evaluate(const std::string& expression, double& outResult, double currentValue = 0.0) {
        std::string trimmed = trim(expression);
        if (trimmed.empty()) return false;

        // Check for relative operators: +=, -=, *=, /=
        if (trimmed.size() >= 2) {
            if (trimmed[0] == '+' && trimmed[1] == '=') {
                double subResult = 0.0;
                if (Evaluate(trimmed.substr(2), subResult, currentValue)) {
                    outResult = currentValue + subResult;
                    return true;
                }
                return false;
            } else if (trimmed[0] == '-' && trimmed[1] == '=') {
                double subResult = 0.0;
                if (Evaluate(trimmed.substr(2), subResult, currentValue)) {
                    outResult = currentValue - subResult;
                    return true;
                }
                return false;
            } else if (trimmed[0] == '*' && trimmed[1] == '=') {
                double subResult = 0.0;
                if (Evaluate(trimmed.substr(2), subResult, currentValue)) {
                    outResult = currentValue * subResult;
                    return true;
                }
                return false;
            } else if (trimmed[0] == '/' && trimmed[1] == '=') {
                double subResult = 0.0;
                if (Evaluate(trimmed.substr(2), subResult, currentValue)) {
                    if (std::abs(subResult) < 1e-12) return false; // Division by zero
                    outResult = currentValue / subResult;
                    return true;
                }
                return false;
            }
        }

        // Relative shortcut: "+ 15" or "* 2"
        if (trimmed.size() >= 2) {
            if (trimmed[0] == '+' && (trimmed[1] == ' ' || trimmed[1] == '\t')) {
                double subResult = 0.0;
                if (Evaluate(trimmed.substr(1), subResult, currentValue)) {
                    outResult = currentValue + subResult;
                    return true;
                }
                return false;
            } else if (trimmed[0] == '*' && (trimmed[1] == ' ' || trimmed[1] == '\t' || std::isdigit(trimmed[1]))) {
                double subResult = 0.0;
                if (Evaluate(trimmed.substr(1), subResult, currentValue)) {
                    outResult = currentValue * subResult;
                    return true;
                }
                return false;
            } else if (trimmed[0] == '/' && (trimmed[1] == ' ' || trimmed[1] == '\t' || std::isdigit(trimmed[1]))) {
                double subResult = 0.0;
                if (Evaluate(trimmed.substr(1), subResult, currentValue)) {
                    if (std::abs(subResult) < 1e-12) return false;
                    outResult = currentValue / subResult;
                    return true;
                }
                return false;
            }
        }

        Parser parser(trimmed);
        return parser.parse(outResult);
    }

private:
    static std::string trim(const std::string& str) {
        size_t first = str.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return "";
        size_t last = str.find_last_not_of(" \t\r\n");
        return str.substr(first, (last - first + 1));
    }

    struct Parser {
        std::string src;
        size_t pos = 0;

        Parser(std::string s) : src(std::move(s)) {}

        bool parse(double& result) {
            skipWhitespace();
            if (pos >= src.size()) return false;
            if (!parseExpression(result)) return false;
            skipWhitespace();
            return pos >= src.size(); // Must consume entire string
        }

        void skipWhitespace() {
            while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' || src[pos] == '\n')) {
                pos++;
            }
        }

        char peek() {
            skipWhitespace();
            return pos < src.size() ? src[pos] : '\0';
        }

        char get() {
            skipWhitespace();
            return pos < src.size() ? src[pos++] : '\0';
        }

        bool match(char expected) {
            skipWhitespace();
            if (pos < src.size() && src[pos] == expected) {
                pos++;
                return true;
            }
            return false;
        }

        // Expression := Term (('+' | '-') Term)*
        bool parseExpression(double& result) {
            if (!parseTerm(result)) return false;

            while (true) {
                char op = peek();
                if (op == '+' || op == '-') {
                    get();
                    double nextTerm = 0.0;
                    if (!parseTerm(nextTerm)) return false;
                    if (op == '+') result += nextTerm;
                    else result -= nextTerm;
                } else {
                    break;
                }
            }
            return true;
        }

        // Term := Power (('*' | '/' | '%') Power)*
        bool parseTerm(double& result) {
            if (!parsePower(result)) return false;

            while (true) {
                char op = peek();
                if (op == '*' || op == '/' || op == '%') {
                    // Check for '**' (exponentiation)
                    if (op == '*' && pos + 1 < src.size() && src[pos + 1] == '*') {
                        pos += 2;
                        double nextPower = 0.0;
                        if (!parsePower(nextPower)) return false;
                        result = std::pow(result, nextPower);
                        continue;
                    }
                    get();
                    double nextVal = 0.0;
                    if (!parsePower(nextVal)) return false;

                    if (op == '*') {
                        result *= nextVal;
                    } else if (op == '/') {
                        if (std::abs(nextVal) < 1e-12) return false;
                        result /= nextVal;
                    } else if (op == '%') {
                        if (std::abs(nextVal) < 1e-12) return false;
                        result = std::fmod(result, nextVal);
                    }
                } else {
                    break;
                }
            }
            return true;
        }

        // Power := Factor ('^' Factor)*
        bool parsePower(double& result) {
            if (!parseFactor(result)) return false;

            while (match('^')) {
                double exponent = 0.0;
                if (!parseFactor(exponent)) return false;
                result = std::pow(result, exponent);
            }
            return true;
        }

        // Factor := ('+' | '-')? Primary
        bool parseFactor(double& result) {
            skipWhitespace();
            char op = peek();
            if (op == '+') {
                get();
                return parseFactor(result);
            }
            if (op == '-') {
                get();
                double subVal = 0.0;
                if (!parseFactor(subVal)) return false;
                result = -subVal;
                return true;
            }
            return parsePrimary(result);
        }

        // Primary := Number | '(' Expression ')' | Identifier | FunctionCall
        bool parsePrimary(double& result) {
            skipWhitespace();
            char c = peek();

            if (c == '(') {
                get(); // consume '('
                if (!parseExpression(result)) return false;
                if (!match(')')) return false;
                return true;
            }

            if (std::isdigit(c) || c == '.') {
                return parseNumber(result);
            }

            if (std::isalpha(c) || c == '_') {
                return parseIdentifierOrFunction(result);
            }

            return false;
        }

        bool parseNumber(double& result) {
            skipWhitespace();
            size_t start = pos;
            bool hasDot = false;

            while (pos < src.size()) {
                char ch = src[pos];
                if (std::isdigit(ch)) {
                    pos++;
                } else if (ch == '.' && !hasDot) {
                    hasDot = true;
                    pos++;
                } else if ((ch == 'e' || ch == 'E') && pos > start) {
                    pos++;
                    if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) {
                        pos++;
                    }
                } else {
                    break;
                }
            }

            if (pos == start) return false;
            std::string numStr = src.substr(start, pos - start);
            try {
                result = std::stod(numStr);
                return true;
            } catch (...) {
                return false;
            }
        }

        bool parseIdentifierOrFunction(double& result) {
            skipWhitespace();
            size_t start = pos;
            while (pos < src.size() && (std::isalnum(src[pos]) || src[pos] == '_')) {
                pos++;
            }
            std::string ident = src.substr(start, pos - start);
            std::string lowerIdent = ident;
            std::transform(lowerIdent.begin(), lowerIdent.end(), lowerIdent.begin(), ::tolower);

            // Constants
            if (lowerIdent == "pi") {
                result = 3.14159265358979323846;
                return true;
            }
            if (lowerIdent == "tau") {
                result = 6.28318530717958647692;
                return true;
            }
            if (lowerIdent == "e") {
                result = 2.71828182845904523536;
                return true;
            }

            // Function calls: ident '(' arg1 [, arg2, ...] ')'
            skipWhitespace();
            if (match('(')) {
                std::vector<double> args;
                if (peek() != ')') {
                    while (true) {
                        double argVal = 0.0;
                        if (!parseExpression(argVal)) return false;
                        args.push_back(argVal);
                        if (match(',')) {
                            continue;
                        }
                        break;
                    }
                }
                if (!match(')')) return false;

                constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
                constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;

                if (lowerIdent == "sqrt" && args.size() == 1) {
                    if (args[0] < 0.0) return false;
                    result = std::sqrt(args[0]);
                    return true;
                }
                if (lowerIdent == "cbrt" && args.size() == 1) {
                    result = std::cbrt(args[0]);
                    return true;
                }
                if (lowerIdent == "abs" && args.size() == 1) {
                    result = std::abs(args[0]);
                    return true;
                }
                if (lowerIdent == "sin" && args.size() == 1) {
                    result = std::sin(args[0] * kDegToRad);
                    return true;
                }
                if (lowerIdent == "cos" && args.size() == 1) {
                    result = std::cos(args[0] * kDegToRad);
                    return true;
                }
                if (lowerIdent == "tan" && args.size() == 1) {
                    result = std::tan(args[0] * kDegToRad);
                    return true;
                }
                if (lowerIdent == "sinr" && args.size() == 1) {
                    result = std::sin(args[0]);
                    return true;
                }
                if (lowerIdent == "cosr" && args.size() == 1) {
                    result = std::cos(args[0]);
                    return true;
                }
                if (lowerIdent == "rad" && args.size() == 1) {
                    result = args[0] * kDegToRad;
                    return true;
                }
                if (lowerIdent == "deg" && args.size() == 1) {
                    result = args[0] * kRadToDeg;
                    return true;
                }
                if (lowerIdent == "floor" && args.size() == 1) {
                    result = std::floor(args[0]);
                    return true;
                }
                if (lowerIdent == "ceil" && args.size() == 1) {
                    result = std::ceil(args[0]);
                    return true;
                }
                if (lowerIdent == "round" && args.size() == 1) {
                    result = std::round(args[0]);
                    return true;
                }
                if (lowerIdent == "pow" && args.size() == 2) {
                    result = std::pow(args[0], args[1]);
                    return true;
                }
                if (lowerIdent == "min" && args.size() == 2) {
                    result = std::min(args[0], args[1]);
                    return true;
                }
                if (lowerIdent == "max" && args.size() == 2) {
                    result = std::max(args[0], args[1]);
                    return true;
                }
                if (lowerIdent == "clamp" && args.size() == 3) {
                    result = std::clamp(args[0], args[1], args[2]);
                    return true;
                }
            }

            return false;
        }
    };
};

} // namespace Engivix::UI
