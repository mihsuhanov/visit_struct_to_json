#ifndef MCX_VISIT_JSON_UTILS_H
#define MCX_VISIT_JSON_UTILS_H

#include <mcx/core.h>
#include <mcx/core/nlohmann/json.hpp>

namespace json_utils {

using Json = nlohmann::json;

enum class codec_errc {
  ok,
  type_mismatch,
  missing_field,
  invalid_value,
  custom_error
};

struct codec_status {
  codec_errc err = codec_errc::ok;
  std::string path;

  static codec_status success() { return {}; }

  static codec_status failure(codec_errc e, std::string p = {}) {
      return codec_status{e, std::move(p)};
  }

  explicit operator bool() const noexcept {
    return err == codec_errc::ok;
  }
};

struct codec_context {
  std::string path;
  // add options, allocators, error sinks, etc. here
};

inline codec_status fail(const codec_context& ctx, codec_errc e) {
  return codec_status::failure(e, ctx.path);
}

template<class T>
using remove_cvref_t = std::remove_cv_t<std::remove_reference_t<T>>;
    
template<class T, class = void>
struct is_iterable : std::false_type {};

template<class T>
struct is_iterable<T, std::void_t<
  decltype(std::declval<T&>().begin()),
  decltype(std::declval<T&>().end()),
  decltype(std::declval<T&>().push_back(
      std::declval<typename T::value_type>()))
>> : std::true_type {};

template<class T, class = void>
struct has_clear : std::false_type {};

template<class T>
struct has_clear<T, std::void_t<
  decltype(std::declval<T&>().clear())
>> : std::true_type {};

enum class codec_kind {
  arithmetic,
  enumeration,
  string,
  iterable,
  visitable,
  custom
};

template<class T>
constexpr codec_kind codec_kind_of() {
  using U = remove_cvref_t<T>;

  if constexpr (std::is_arithmetic_v<U>)
    return codec_kind::arithmetic;
  else if constexpr (std::is_enum_v<U>)
    return codec_kind::enumeration;
  else if constexpr (std::is_same_v<U, std::string>)
    return codec_kind::string;
  else if constexpr (visit_struct::traits::is_visitable<U>::value)
    return codec_kind::visitable;
  else if constexpr (is_iterable<U>::value)
    return codec_kind::iterable;
  else
    return codec_kind::custom;
}

template<class T>
inline constexpr codec_kind codec_kind_v = codec_kind_of<T>();

template<class> struct always_false : std::false_type {};

template<class T, class Enable = void>
struct codec;

template<class T>
codec_status encode_value(Json& out, const T& value, codec_context& ctx);

template<class T>
codec_status decode_value(const Json& in, T& value, codec_context& ctx);

template<class T, class Enable>
struct codec {
    static_assert(always_false<T>::value,
        "No codec for this type. Specialize codec<T>.");
};

template<class T>
struct codec<T, std::enable_if_t<
    codec_kind_v<T> == codec_kind::arithmetic>>
{
  static codec_status encode(Json& out, const T& value, codec_context&) {
    out = value;
    return {};
  }

  static codec_status decode(const Json& in, T& value, codec_context& ctx) {
    using U = std::remove_cv_t<T>;

    if constexpr (std::is_same_v<U, bool>) {
      if (!in.is_boolean())
        return fail(ctx, codec_errc::type_mismatch);
      value = in.get<bool>();
    }
    else if constexpr (std::is_integral_v<U>) {
      if (!in.is_number_integer() && !in.is_number_unsigned())
        return fail(ctx, codec_errc::type_mismatch);
      try {
        value = in.get<U>();
      } catch (...) {
        return fail(ctx, codec_errc::invalid_value);
      }
    }
    else {
      if (!in.is_number())
        return fail(ctx, codec_errc::type_mismatch);
      try {
        value = in.get<U>();
      } catch (...) {
        return fail(ctx, codec_errc::invalid_value);
      }
    }

    return {};
  }
};

template<class T>
struct codec<T, std::enable_if_t<
  codec_kind_v<T> == codec_kind::string>>
{
  static codec_status encode(Json& out, const T& value, codec_context&) {
    out = value;
    return {};
  }

  static codec_status decode(const Json& in, T& value, codec_context& ctx) {
    if (!in.is_string())
        return fail(ctx, codec_errc::type_mismatch);
    value = in.get<T>();
    return {};
  }
};

template<class T>
struct codec<T, std::enable_if_t<
  codec_kind_v<T> == codec_kind::iterable>>
{
  using value_type = typename T::value_type;

  static codec_status encode(Json& out, const T& container,
                              codec_context& ctx) {
    out = Json::array();

    for (const auto& element : container) {
      Json je;
      auto st = encode_value(je, element, ctx);
      if (!st) return st;
      out.push_back(std::move(je));
    }

    return {};
  }

  static codec_status decode(const Json& in, T& container,
                              codec_context& ctx) {
    if (!in.is_array())
      return fail(ctx, codec_errc::type_mismatch);

    if constexpr (has_clear<T>::value)
      container.clear();

    for (const auto& je : in) {
      value_type element{};
      auto st = decode_value(je, element, ctx);
      if (!st) return st;
      container.push_back(std::move(element));
    }

    return {};
  }
};

template<class T>
struct codec<T, std::enable_if_t<
  codec_kind_v<T> == codec_kind::visitable>>
{
  static codec_status encode(Json& out, const T& object,
                              codec_context& ctx) {
    out = Json::object();

    codec_status status;

    visit_struct::for_each(object,
      [&](const char* name, const auto& field) {
          if (!status) return;

          Json jf;
          status = encode_value(jf, field, ctx);
          if (status)
            out[name] = std::move(jf);
      });

    return status;
  }

  static codec_status decode(const Json& in, T& object,
                              codec_context& ctx) {
    if (!in.is_object())
      return fail(ctx, codec_errc::type_mismatch);

    codec_status status;

    visit_struct::for_each(object,
      [&](const char* name, auto& field) {
        if (!status) return;

        auto it = in.find(name);
        if (it == in.end()) {
          status = fail(ctx, codec_errc::missing_field);
          return;
        }

        status = decode_value(*it, field, ctx);
      }
    );

    return status;
  }
};

template<class T>
struct codec<T, std::enable_if_t<
    codec_kind_v<T> == codec_kind::enumeration>>
{
  using U = std::underlying_type_t<T>;

  static codec_status encode(Json& out, const T& value, codec_context&) {
    out = static_cast<U>(value);
    return {};
  }

  static codec_status decode(const Json& in, T& value, codec_context& ctx) {
    if (!in.is_number_integer() && !in.is_number_unsigned())
      return fail(ctx, codec_errc::type_mismatch);

    try {
      value = static_cast<T>(in.get<U>());
    } catch (...) {
      return fail(ctx, codec_errc::invalid_value);
    }

    return {};
  }
};

template<class T, std::size_t N>
struct codec<T[N], void>
{
  static codec_status encode(Json& out, const T (&value)[N],
                              codec_context& ctx) {
    out = Json::array();

    for (std::size_t i = 0; i < N; ++i) {
      Json je;
      auto st = encode_value(je, value[i], ctx);
      if (!st) return st;
      out.push_back(std::move(je));
    }

    return {};
  }

  static codec_status decode(const Json& in, T (&value)[N],
                              codec_context& ctx) {
    if (!in.is_array())
      return fail(ctx, codec_errc::type_mismatch);
    if (in.size() != N)
      return fail(ctx, codec_errc::invalid_value);

    for (std::size_t i = 0; i < N; ++i) {
      auto st = decode_value(in[i], value[i], ctx);
      if (!st) return st;
    }

    return {};
  }
};

template<class T>
codec_status encode_value(Json& out, const T& value, codec_context& ctx) {
  using U = remove_cvref_t<T>;
  return codec<U>::encode(out, value, ctx);
}

template<class T>
codec_status decode_value(const Json& in, T& value, codec_context& ctx) {
  using U = remove_cvref_t<T>;
  return codec<U>::decode(in, value, ctx);
}


} // namespace json_utils

#endif // MCX_JSON_UTILS_H
