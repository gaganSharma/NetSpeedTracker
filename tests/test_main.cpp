#include <iostream>

int RunTelemetryTests();

int main() {
    int failures = 0;
    failures += RunTelemetryTests();

    if (failures == 0) {
        std::cout << "All tests passed.\n";
        return 0;
    }

    std::cerr << failures << " test(s) failed.\n";
    return 1;
}
