// The same verifier as a native program: JSON on stdin, the verdict on stdout.
#include <iostream>
#include <iterator>
#include "verify_json.h"
int main() {
    std::string in((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
    std::cout << gk::verifyJson(gkGameSpec(), in) << "\n";
}
