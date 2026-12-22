#include <unistd.h>

int main(void)
{
    const char message[] = "Sparse Copy initialized successfully.\n";

    if (write(STDOUT_FILENO, message, sizeof(message) - 1) == -1)
    {
        return 1;
    }

    return 0;
}