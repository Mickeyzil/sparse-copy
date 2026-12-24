/*
 * Systems Programming - Assignment 1
 * Program: Sparse File Copy
 * Author: Mickey Zilberman
 *
 * Copies regular files using Linux system calls while
 * representing runs of ASCII zeros and binary zeros
 * as sparse file holes.
 *
 * The program preserves the logical file size and
 * access permissions, supports configurable buffer
 * sizes, and prevents accidental self-overwriting.
 */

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

static int write_text(int fd, const char *message);

static int confirm_overwrite(const char *destination_file);

static int prepare_destination(const char *destination_file,
    const struct stat *source_stat,
    int *destination_fd
);

static int write_all(int fd,const void *buffer,size_t count);

static int is_sparse_byte(unsigned char byte);

static int copy_sparse(int src_fd,int dst_fd,
    unsigned char *buffer,
    size_t buffer_size
);

static int preserve_permissions(int dst_fd,const struct stat *source_stat);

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

    if (check_same_file(
            &source_stat,
            config.destination_file) != 0)
    {
        close_checked(src_fd);
        return 1;
    }

    /* Allocate the copy buffer. */
    unsigned char *buffer = malloc(config.buffer_size);

    if (buffer == NULL)
    {
        print_system_error("Error allocating buffer");
        close_checked(src_fd);
        return 1;
    }

    /* Prepare the destination file. */
    int dst_fd;

    int result = prepare_destination(
        config.destination_file,
        &source_stat,
        &dst_fd
    );

    if (result <= 0)
    {
        free(buffer);

        int close_result = close_checked(src_fd);

        if (result == -1 || close_result != 0)
        {
            return 1;
        }

        return 0;
    }

    /* Execute the sparse copy operation. */
    int status = copy_sparse(
        src_fd,
        dst_fd,
        buffer,
        config.buffer_size
    );

    /* Preserve permissions after a successful copy. */
    if (status == 0)
    {
        if (preserve_permissions(dst_fd, &source_stat) != 0)
        {
            status = 1;
        }
    }

    /* Release all allocated resources. */
    free(buffer);

    if (close_checked(dst_fd) != 0)
    {
        status = 1;
    }

    if (close_checked(src_fd) != 0)
    {
        status = 1;
    }

    return status;
}

/* ==================== Function Implementations ==================== */

/*
 * Identify a byte that can be represented
 * as part of a sparse-file hole.
 */
static int is_sparse_byte(unsigned char byte)
{
    return byte == '0' || byte == '\0';
}

/*
 * Write an error message to standard error.
 */
static int print_error(const char *message)
{
    return write_text(STDERR_FILENO, message);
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

    /*
     * When only one optional argument is provided,
     * interpret a digit-only string as a buffer size.
     * Otherwise, interpret it as the destination path.
     *
     * When both optional arguments are omitted,
     * use the predefined destination and buffer size.
     */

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
    /*
     * O_RDONLY opens the source for reading only.
     * O_NONBLOCK avoids waiting for a FIFO peer before
     * validating the file type with fstat and S_ISREG.
     */
    int src_fd = open(source_file, O_RDONLY | O_NONBLOCK);

    if (src_fd == -1)
    {
        print_system_error("Error opening source file");
        return -1;
    }

    /*
     * Retrieve metadata from the opened descriptor. The
     * following S_ISREG check rejects non-regular files.
     */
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

    /*
     * The combination of device ID and inode number
     * identifies a file within the system.
     *
     * Comparing both values prevents self-overwriting,
     * including access through hard links, symbolic links,
     * and different paths referring to the same file.
     */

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

/*
 * Write a complete text message to a file descriptor.
 * Handle partial writes and EINTR.
 */
static int write_text(int fd, const char *message)
{
    return write_all(fd, message, strlen(message));
}

/*
 * Check whether the destination exists and request
 * confirmation before overwriting it.
 *
 * Return 1 to continue, 0 to abort, or -1 on error.
 */
static int confirm_overwrite(const char *destination_file)
{
    /* Ask for confirmation until valid input is received. */
    while (1)
    {
        if (write_text(STDOUT_FILENO, "Destination file '") != 0 ||
            write_text(STDOUT_FILENO, destination_file) != 0 ||
            write_text(
                STDOUT_FILENO,
                "' already exists. Copying will overwrite its contents.\n"
                "Do you want to continue? (y/n): "
            ) != 0)
        {
            print_system_error("Error writing confirmation prompt");
            return -1;
        }

        char answer = '\0';
        int count = 0;

        /* Read one complete input line. */
        while (1)
        {
            char ch;

            ssize_t result = read(STDIN_FILENO, &ch, 1);

            if (result == -1)
            {
                if (errno == EINTR)
                {
                    continue;
                }

                print_system_error("Error reading user input");
                return -1;
            }

            if (result == 0)
            {
                /* EOF: abort safely without overwriting. */
                if (write_text(
                        STDOUT_FILENO,
                        "Copy operation aborted by user.\n"
                    ) != 0)
                {
                    print_system_error("Error writing abort message");
                    return -1;
                }

                return 0;
            }

            if (ch == '\n')
            {
                break;
            }

            if (count == 0)
            {
                answer = ch;
            }

            if (count < 2)
            {
                count++;
            }
        }

        /* Accept only a single valid character. */
        if (count == 1)
        {
            if (answer == 'y' || answer == 'Y')
            {
                return 1;
            }

            if (answer == 'n' || answer == 'N')
            {
                if (write_text(
                        STDOUT_FILENO,
                        "Copy operation aborted by user.\n"
                    ) != 0)
                {
                    print_system_error("Error writing abort message");
                    return -1;
                }

                return 0;
            }
        }

        /* Invalid input: repeat the confirmation prompt. */
    }
}

/*
 * Prepare the destination file safely.
 *
 * Return 1 on success, 0 on user cancellation,
 * or -1 on error.
 */
static int prepare_destination(const char *destination_file,
    const struct stat *source_stat,int *destination_fd)
{
    struct stat destination_stat;

    /* Check whether the destination exists. ENOENT allows creation. */
    if (stat(destination_file, &destination_stat) == -1)
    {
        if (errno != ENOENT)
        {
            print_system_error("Error checking destination file");
            return -1;
        }

        /*
         * O_WRONLY opens the destination for writing.
         * O_CREAT creates a new file.
         * O_EXCL prevents overwriting a file that appeared
         * after the existence check.
         *
         * Initially use restrictive permissions (0600).
         * The source permissions are applied after copying.
         */
        int fd = open(
            destination_file,
            O_WRONLY | O_CREAT | O_EXCL,
            0600
        );

        if (fd == -1)
        {
            print_system_error("Error creating destination file");
            return -1;
        }

        *destination_fd = fd;
        return 1;
    }

    /* Reject unsupported destination types. */
    if (!S_ISREG(destination_stat.st_mode))
    {
        print_error("Error: destination is not a regular file.\n");
        return -1;
    }

    /* Ask before overwriting an existing file. */
    int confirmation = confirm_overwrite(destination_file);

    if (confirmation <= 0)
    {
        return confirmation;
    }

    /*
     * Open the existing destination without O_TRUNC.
     *
     * Immediate truncation could destroy the contents
     * before verifying the identity of the opened file.
     *
     * O_NONBLOCK avoids waiting for a FIFO peer if the
     * destination has been replaced since the stat check.
     */
    int fd = open(
        destination_file,
        O_WRONLY | O_NONBLOCK
    );

    if (fd == -1)
    {
        print_system_error("Error opening destination file");
        return -1;
    }

    struct stat opened_stat;

    if (fstat(fd, &opened_stat) == -1)
    {
        print_system_error("Error checking opened destination");
        close_checked(fd);
        return -1;
    }

    /* Prevent overwriting an unexpected file. */
    if (!S_ISREG(opened_stat.st_mode) ||
        opened_stat.st_ino != destination_stat.st_ino ||
        opened_stat.st_dev != destination_stat.st_dev ||
        (opened_stat.st_ino == source_stat->st_ino &&
         opened_stat.st_dev == source_stat->st_dev))
    {
        print_error(
            "Error: destination changed or refers "
            "to the source file.\n"
        );

        close_checked(fd);
        return -1;
    }

    /*
     * Truncate the destination only after overwrite
     * confirmation and successful file identity validation.
     *
     * This separates file opening from the destructive
     * truncation operation and reduces the risk of
     * accidental data loss.
     */
    if (ftruncate(fd, 0) == -1)
    {
        print_system_error("Error truncating destination file");
        close_checked(fd);
        return -1;
    }

    *destination_fd = fd;

    return 1;
}

/*
 * Write all requested bytes to a file descriptor.
 * Handle partial writes and EINTR.
 */
static int write_all(int fd,const void *buffer,size_t count)
{
    const unsigned char *data = buffer;

    /*
     * A successful write() may transfer fewer bytes
     * than requested.
     *
     * Continue writing the remaining bytes until the
     * entire data run has been transferred.
     *
     * Retry interrupted operations when errno is EINTR.
     */
    while (count > 0)
    {
        ssize_t written = write(fd, data, count);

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
            errno = EIO;
            return 1;
        }

        data += written;
        count -= (size_t)written;
    }

    return 0;
}


/*
 * Copy the source file using sparse-file techniques.
 *
 * Consecutive zero bytes are skipped using lseek().
 * Consecutive data bytes are written using write_all().
 *
 * Return 0 on success or 1 on failure.
 */
static int copy_sparse(int src_fd,int dst_fd,
    unsigned char *buffer,size_t buffer_size)
{
    off_t total_bytes_read = 0;

    while (1)
    {
        /* Read the next buffer from the source file. */
        ssize_t bytes_read = read(
            src_fd,
            buffer,
            buffer_size
        );

        /* Handle read errors and interrupted calls. */
        if (bytes_read == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }

            print_system_error("Error reading source file");
            return 1;
        }

        /* End of source file. */
        if (bytes_read == 0)
        {
            break;
        }

        /* Track the logical size of the source data. */
        total_bytes_read += (off_t)bytes_read;

        size_t i = 0;
        size_t length = (size_t)bytes_read;

        /*
         * Divide the current buffer into consecutive sparse
         * runs and data runs. Process each complete run with
         * one seek or a full-write loop instead of issuing
         * system calls for individual bytes unnecessarily.
         */
        while (i < length)
        {
            size_t start = i;
            int sparse = is_sparse_byte(buffer[i]);

            /* Find the end of the current run. */
            while (i < length &&
                   is_sparse_byte(buffer[i]) == sparse)
            {
                i++;
            }

            size_t run_length = i - start;

            if (sparse)
            {
                /*
                 * SEEK_CUR advances the destination file offset
                 * relative to its current position.
                 *
                 * Skipping zero runs instead of writing them allows
                 * the filesystem to represent unwritten ranges as
                 * sparse holes when filesystem allocation permits.
                 */
                if (lseek(
                        dst_fd,
                        (off_t)run_length,
                        SEEK_CUR
                    ) == (off_t)-1)
                {
                    print_system_error(
                        "Error seeking destination file"
                    );

                    return 1;
                }
            }
            else
            {
                /* Write the complete data run. */
                if (write_all(
                        dst_fd,
                        buffer + start,
                        run_length
                    ) != 0)
                {
                    print_system_error(
                        "Error writing destination file"
                    );

                    return 1;
                }
            }
        }
    }

    /*
     * Seeking beyond the end of a file does not
     * automatically increase its logical size.
     *
     * Set the exact final size to preserve trailing
     * zero runs and handle files containing only zeros.
     */
    if (ftruncate(dst_fd, total_bytes_read) == -1)
    {
        print_system_error("Error setting final file size");
        return 1;
    }

    return 0;
}

/*
 * Preserve the source file access permissions.
 */
static int preserve_permissions(
    int dst_fd,
    const struct stat *source_stat)
{
    /*
     * The 0777 mask extracts the read, write, and execute
     * permission bits for the owner, group, and others.
     *
     * fchmod applies these permissions directly to the
     * opened destination file descriptor.
     */
    if (fchmod(
            dst_fd,
            source_stat->st_mode & 0777
        ) == -1)
    {
        print_system_error(
            "Error preserving file permissions"
        );

        return 1;
    }

    return 0;
}