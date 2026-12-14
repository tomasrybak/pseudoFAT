#pragma once

/**
 * Outcome of a filesystem operation. The core never prints; callers turn a
 * Result into the user-facing message with to_message().
 */
enum class Result {
    Ok,
    FileNotFound,       // source file / item does not exist
    PathNotFound,       // target path or directory does not exist
    Exist,              // target name is already taken
    NotEmpty,           // directory to remove still has items
    CannotCreateFile,   // no space, full directory, bad size, I/O failure
    IoError,            // disk file cannot be read; not defined by the spec
    InvalidName,        // name too long or invalid characters
    InvalidArgument,    // operation not allowed on this item, e.g. rmdir /
    NoContiguousSpace,  // cannot allocate a contiguous run of clusters (defrag command)
};

/**
 * @param result outcome of an operation
 * @return message required by the assignment, word for word
 */
constexpr const char* to_message(Result result) {
    switch (result) {
        case Result::Ok:               return "OK";
        case Result::FileNotFound:     return "FILE NOT FOUND";
        case Result::PathNotFound:     return "PATH NOT FOUND";
        case Result::Exist:            return "EXIST";
        case Result::NotEmpty:         return "NOT EMPTY";
        case Result::CannotCreateFile: return "CANNOT CREATE FILE";
        case Result::IoError:          return "I/O ERROR";
        case Result::InvalidName:      return "INVALID NAME";
        case Result::InvalidArgument:  return "INVALID ARGUMENT";
        case Result::NoContiguousSpace: return "NO CONTIGUOUS SPACE";
    }
    return "UNKNOWN ERROR";
}
