/** Error codes shared by the Node.js and browser entries. */
export type VideoBoxErrorCode =
  | "INVALID_ARGUMENT"
  | "IO_ERROR"
  | "UNSUPPORTED_FORMAT"
  | "PARSE_ERROR"
  | "NOT_IMPLEMENTED";

/** Error thrown by all public API functions. */
export class VideoBoxError extends Error {
  readonly code: VideoBoxErrorCode;

  constructor(code: VideoBoxErrorCode, message: string) {
    super(message);
    this.name = "VideoBoxError";
    this.code = code;
  }
}

/** Normalizes error codes coming from the C++ core (e.g. "io_error"). */
export const normalizeErrorCode = (code: string | undefined): VideoBoxErrorCode => {
  switch ((code ?? "").toUpperCase()) {
    case "INVALID_ARGUMENT":
      return "INVALID_ARGUMENT";
    case "IO_ERROR":
      return "IO_ERROR";
    case "UNSUPPORTED_FORMAT":
      return "UNSUPPORTED_FORMAT";
    case "PARSE_ERROR":
      return "PARSE_ERROR";
    case "NOT_IMPLEMENTED":
      return "NOT_IMPLEMENTED";
    default:
      return "PARSE_ERROR";
  }
};
