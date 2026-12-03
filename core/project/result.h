#pragma once
#include <QString>
#include <variant>
namespace gams {
struct Error {
    QString code, message, location;
};
template <class T> class Result {
    std::variant<T, Error> value_;

  public:
    Result(T value) : value_(std::move(value)) {}
    Result(Error error) : value_(std::move(error)) {}
    explicit operator bool() const { return std::holds_alternative<T>(value_); }
    const T& value() const { return std::get<T>(value_); }
    const Error& error() const { return std::get<Error>(value_); }
};
} // namespace gams
