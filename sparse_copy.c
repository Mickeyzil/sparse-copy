
#define _POSIX_C_SOURCE 200809L

/* ==================== Includes ==================== */

#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>

/* ==================== Constants ==================== */

#define DEFAULT_DESTINATION_FILE "sparse_output_10mb"
#define DEFAULT_BUFFER_SIZE 4096
#define MIN_BUFFER_SIZE 64
#define MAX_BUFFER_SIZE 1048576

/* ==================== Data Structures ==================== */

/*
 * Stores the configuration of the copy operation.
 */
typedef struct
{
    const char *source_file;
    const char *destination_file;
    size_t buffer_size;
} CopyConfig;

/* ==================== Function Prototypes ==================== */

static int print_error(const char *message);

static void print_system_error(const char *operation);

static int close_checked(int fd);

static int is_numeric(const char *argument);

static int parse_buffer_size(const char *argument,size_t *buffer_size);

static int parse_arguments(int argc, char *argv[],CopyConfig *config);

static int validate_source(const char *source_file,struct stat *source_stat);

static int check_same_file(const struct stat *source_stat,const char *destination_file);

/* ==================== Main Function ==================== */

int main(int argc, char *argv[])
{
    CopyConfig config;

    if (parse_arguments(argc, argv, &config) != 0)
    {
        return 1;
    }

    struct stat source_stat;

    int src_fd = validate_source(
        config.source_file,
        &source_stat
    );

    if (src_fd == -1)
    {
        return 1;
    }

    /* Prevent self-overwriting. */
    if (check_same_file(
            &source_stat,
            config.destination_file) != 0)
    {
        close_checked(src_fd);
        return 1;
    }

    if (close_checked(src_fd) != 0)
    {
        return 1;
    }

    return 0;
}

/* ==================== Function Implementations ==================== */

/*
 * Write a complete error message to standard error.
 * Handle partial writes and interrupted system calls.
 */
static int print_error(const char *message)
{
    size_t remaining = strlen(message);

    while (remaining > 0)
    {
        ssize_t written = write(
            STDERR_FILENO,
            message,
            remaining
        );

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
 * Display the operation that failed and its system error.
 */
static void print_system_error(const char *operation)
{
    int saved_errno = errno;

    print_error(operation);
    print_error(": ");
    print_error(strerror(saved_errno));
    print_error("\n");
}

/*
 * Close a file descriptor and check for errors.
 */
static int close_checked(int fd)
{
    if (close(fd) == -1)
    {
        print_system_error("Error closing file");
        return 1;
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
static int parse_buffer_size(const char *argument, size_t *buffer_size)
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
static int parse_arguments(int argc,char *argv[],CopyConfig *config)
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
                argv[2],
                &config->buffer_size
            );
        }

        config->destination_file = argv[2];
    }
    else if (argc == 4)
    {
        config->destination_file = argv[2];

        return parse_buffer_size(
            argv[3],
            &config->buffer_size
        );
    }

    return 0;
}

/*
 * Open the source file and verify that it is a regular file.
 * Return its file descriptor on success, or -1 on failure.
 */
static int validate_source(const char *source_file,struct stat *source_stat)
{
    int src_fd = open(source_file, O_RDONLY | O_NONBLOCK);

    if (src_fd == -1)
    {
        print_system_error("Error opening source file");
        return -1;
    }

    if (fstat(src_fd, source_stat) == -1)
    {
        print_system_error("Error reading source file attributes");
        close_checked(src_fd);
        return -1;
    }

    if (!S_ISREG(source_stat->st_mode))
    {
        print_error("Error: source is not a regular file.\n");
        close_checked(src_fd);
        return -1;
    }

    return src_fd;
}

/*
 * Prevent self-overwriting by comparing
 * the source and destination inode and device IDs.
 */
static int check_same_file(const struct stat *source_stat,const char *destination_file)
{
    struct stat destination_stat;

    if (stat(destination_file, &destination_stat) == -1)
    {
        if (errno == ENOENT)
        {
            return 0;
        }

        print_system_error(
            "Error checking destination file"
        );

        return 1;
    }

    if (source_stat->st_ino == destination_stat.st_ino &&
        source_stat->st_dev == destination_stat.st_dev)
    {
        print_error(
            "Error: source and destination "
            "refer to the same file.\n"
        );

        return 1;
    }

    return 0;
}