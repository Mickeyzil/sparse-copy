
#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>

#define DEFAULT_DESTINATION_FILE "sparse_output_10mb"
#define DEFAULT_BUFFER_SIZE 4096
#define MIN_BUFFER_SIZE 64
#define MAX_BUFFER_SIZE 1048576

/*
 * Stores the configuration of the copy operation.
 */
typedef struct
{
    const char *source_file;
    const char *destination_file;
    size_t buffer_size;
} CopyConfig;

/*
 * Write a complete error message to standard error.
 * Handle partial writes and interrupted system calls.
 */
static int print_error(const char *message)
{
    size_t remaining = strlen(message);

    while (remaining > 0)
    {
        ssize_t written = write(STDERR_FILENO, message, remaining);

        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            return 1;
        }

        if (written == 0)
        {
            return 1;
        }

        message += written;
        remaining -= (size_t)written;
    }

    return 0;
}

/*
 * Check whether an argument contains only decimal digits.
 */
static int is_numeric(const char *argument)
{
    if (*argument == '\0')
    {
        return 0;
    }

    while (*argument != '\0')
    {
        if (*argument < '0' || *argument > '9')
        {
            return 0;
        }

        argument++;
    }

    return 1;
}

/*
 * Convert and validate the requested buffer size.
 */
static int parse_buffer_size(const char *argument,
                             size_t *buffer_size)
{
    char *endptr;

    errno = 0;

    long value = strtol(argument, &endptr, 10);

    if (errno == ERANGE ||
        endptr == argument ||
        *endptr != '\0' ||
        value < MIN_BUFFER_SIZE ||
        value > MAX_BUFFER_SIZE)
    {
        print_error(
            "Error: buffer size must be an integer "
            "between 64 and 1048576 bytes.\n"
        );

        return 1;
    }

    *buffer_size = (size_t)value;

    return 0;
}

/*
 * Validate command-line arguments and initialize
 * the copy configuration.
 */
static int parse_arguments(int argc, char *argv[],CopyConfig *config)
{
    if (argc < 2 || argc > 4)
    {
        print_error(
            "Usage: ./sparse_copy <source_file> "
            "[destination_file] [buffer_size]\n"
        );

        return 1;
    }

    /* Initialize default configuration. */
    config->source_file = argv[1];
    config->destination_file = DEFAULT_DESTINATION_FILE;
    config->buffer_size = DEFAULT_BUFFER_SIZE;

    if (argc == 3)
    {
        if (is_numeric(argv[2]))
        {
            return parse_buffer_size(
                argv[2], &config->buffer_size
            );
        }

        config->destination_file = argv[2];
    }

    else if (argc == 4)
    {
        config->destination_file = argv[2];

        return parse_buffer_size(
            argv[3], &config->buffer_size
        );
    }

    return 0;
}

int main(int argc, char *argv[])
{
    CopyConfig config;

    if (parse_arguments(argc, argv, &config) != 0)
    {
        return 1;
    }

    return 0;
}
