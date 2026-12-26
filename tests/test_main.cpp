#include <iostream>

int RunTelemetryTests();
int RunHostLookupTests();
int RunNetworkActivityTests();
int RunCliTests();
int RunTaskbarTests();
int RunRendererTests();
int RunFlyoutTests();
int RunTodoTests();
int RunConfigTests();
int RunAppTests();

int main() {
    int failures = 0;
    failures += RunTelemetryTests();
    failures += RunHostLookupTests();
    failures += RunNetworkActivityTests();
    failures += RunCliTests();
    failures += RunTaskbarTests();
    failures += RunRendererTests();
    failures += RunFlyoutTests();
    failures += RunTodoTests();
    failures += RunConfigTests();
    failures += RunAppTests();

    if (failures == 0) {
        std::cout << "All tests passed.\n";
        return 0;
    }

    std::cerr << failures << " test(s) failed.\n";
    return 1;
}
