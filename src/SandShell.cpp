#include "Interpreter.h"
#include "SetColor.h"
#include "prepross.h"
#include "RuntimeValue.cpp"
#include "analyzer.cpp"
#include "Interpreter.cpp"

#include <cstdlib>
namespace fs = std::filesystem;

static int count_token(const std::string &buf, const std::string &tok)
{
    int cnt = 0;
    size_t pos = 0;
    while ((pos = buf.find(tok, pos)) != std::string::npos)
    {
        cnt++;
        pos += tok.size();
    }
    return cnt;
}

static int repl_main(const std::string &exePathRaw)
{
    Console::setColor(Console::Color::Yellow);
    std::cout << "SandScript ";
    Console::setColor(Console::Color::Green);
    std::cout << "Shell ";
    Console::setColor(Console::Color::Magenta);
    std::cout << "3.2.0";
    Console::setColor(Console::Color::BrightGreen);
    std::cout << "Release (enter exit/quit to exit | enter copyright to get license information | enter help to get help information)" << std::endl;
    Console::setColor(Console::Color::Reset);
    Interpreter interp;
    fs::path exePath = fs::absolute(exePathRaw);

    std::string multi_buf;
    int block_depth = 0;
    std::string line;

    while (true)
    {
        if (block_depth > 0)
        {
            Console::setColor(Console::Color::Cyan);
            std::cout << "  ... ";
            Console::setColor(Console::Color::Reset);
        }
        else
        {
            Console::setColor(Console::Color::Cyan);
            std::cout << ">>> ";
            Console::setColor(Console::Color::Reset);
        }
        if (!std::getline(std::cin, line))
        {
            std::cout << "\n";
            break;
        }

        size_t first = line.find_first_not_of(" \t");
        std::string trim;
        if (first == std::string::npos)
            trim = "";
        else
            trim = line.substr(first);

        if (trim == "exit" || trim == "quit")
        {
            return 0;
        }
        if (trim == "copyright")
        {
            std::system("QSandi --copyright");
            std::system("QSandi --copyright-apache");
            continue;
        }
        if (trim == "help")
        {
            std::system("QSandi --help");
            continue;
        }
        multi_buf.append(line);
        multi_buf.append("\n");

        block_depth += count_token(line, "begin");
        block_depth -= count_token(line, "end");

        if (block_depth > 0)
        {
            continue;
        }

        std::string source = multi_buf;
        multi_buf.clear();
        block_depth = 0;

        try
        {

            std::string processed = preprocess_source(source, exePath);
            auto ast = parse_source(processed);
            interp.retainedAstRoots.push_back(std::move(ast));
            EvalFrame frame;
            RuntimeVal ret = interp.eval(interp.retainedAstRoots.back().get(), &interp.global, frame);
#ifdef SAND_ENABLE_QT_WIDGETS
            interp.runWidgets();
#endif
            if (ret.type() != RtKind::NULL_VALUE)
            {
                Console::setColor(Console::Color::Cyan);
                std::cout << "=> " << ret.to_string() << "\n";
                Console::setColor(Console::Color::Reset);
            }

            if (interp.isExit)
            {
                return interp.exitCode;
            }
        }
        catch (std::exception &e)
        {
            Console::setColor(Console::Color::Red);
            std::cerr << "[REPL Error] " << e.what() << "\n";
            Console::setColor(Console::Color::Reset);
        }
        catch (...)
        {
            Console::setColor(Console::Color::Red);
            std::cerr << "[Unknown REPL Error] " << "\n";
            Console::setColor(Console::Color::Reset);
        }
    }
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    std::system("chcp 65001 > nul");
#endif
    return repl_main(argv[0]);
}