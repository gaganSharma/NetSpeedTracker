#include "netspeed/app/AppController.h"

int WINAPI wWinMain(HINSTANCE hInstance,
                    HINSTANCE /*hPrevInstance*/,
                    LPWSTR    /*lpCmdLine*/,
                    int       nCmdShow) {
    netspeed::app::AppController app;
    return app.Run(hInstance, nCmdShow);
}
