// MadUAE AmigaOS program template.
//
// Builds to an AmigaOS (OFS) disk, out/<name>.adf, that boots and runs this program from s/startup-sequence. It uses
// dos.library to print to the shell window, so it behaves like any other AmigaOS command.
//
// Ctrl+F5 builds and boots it. F9 sets a breakpoint, F5 continues, F10 steps over a line, F11 steps into it.

#include <proto/exec.h>
#include <proto/dos.h>

struct DosLibrary* DOSBase;

static void Print(const char* text)
{
    LONG length = 0;
    while (text[length])
        length++;
    Write(Output(), (APTR)text, length);
}

static void PrintNumber(int value)
{
    char buffer[12];
    char* p = buffer + sizeof buffer - 1;
    *p = 0;
    do
    {
        *--p = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    Print(p);
}

int main(void)
{
    DOSBase = (struct DosLibrary*)OpenLibrary((CONST_STRPTR)"dos.library", 0);
    if (!DOSBase)
        return 20;

    Print("Hello from MadUAE!\n");
    for (int i = 1; i <= 5; i++)
    {
        Print("Counting ");
        PrintNumber(i);
        Print("\n");
        Delay(25);
    }

    CloseLibrary((struct Library*)DOSBase);
    return 0;
}
