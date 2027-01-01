#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

extern "C" int QuarkEngineRunGame();

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;
    return QuarkEngineRunGame();
}
