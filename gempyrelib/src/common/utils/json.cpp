#include <any>
#include "gempyre_utils.h"
#include <nlohmann/json.hpp>
// for convenience
using json = nlohmann::json;

// helper type for the visitor #4
template<class... Ts>
struct overloaded : Ts... { using Ts::operator()...; };
// explicit deduction guide (not needed as of C++20)
template<class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

static GempyreUtils::Result<json> anyToJson(const std::any& value);
static GempyreUtils::Result<std::any> jsonToAny(const json& value, GempyreUtils::MapType map_type);

template<class T>
static GempyreUtils::Result<json> containertoJson(const std::any& any) {
    if(const auto* v = std::any_cast<std::vector<T>>(&any)) {
        auto array = json::array();
        int p = 0;
        for(const auto& a : *v) {
            const auto o = anyToJson(a);
            ++p;
            if(!o.has_value())
                return GempyreUtils::make_error<json>("Not Vec", p);
            array.push_back(*o);
        }
        return array;
    } else if(const auto* h = std::any_cast<std::unordered_map<std::string, T>>(&any)) {
        auto obj = json::object();
        for(const auto& [k, a] : *h) {
            const auto o = anyToJson(a);
            if(!o.has_value())
                return GempyreUtils::make_error<json>("Not Hash", k);
            obj.emplace(k, *o);
        }
        return obj;
    } else if(const auto* h0 = std::any_cast<std::map<std::string, T>>(&any)) {
        auto obj = json::object();
        for(const auto& [k, a] : *h0) {
            const auto o = anyToJson(a);
            if(!o.has_value())
                return GempyreUtils::make_error<json>("Not Map", k);
            obj.emplace(k, *o);
        }
        return obj;
    }
    return GempyreUtils::make_error<json>("Invalid");
}

static GempyreUtils::Result<json> anyToJson(const std::any& any) {
    if(const auto* i = std::any_cast<int>(&any))
        return json(*i);
    if(const auto* d = std::any_cast<double>(&any))
        return json(*d);
    if(const auto* b = std::any_cast<bool>(&any))
        return json(*b);
    if(const auto* s = std::any_cast<std::string>(&any))
        return json(*s);
    if(const auto* sv = std::any_cast<std::string_view>(&any))
        return json(*sv);
    if(const auto* n = std::any_cast<std::nullptr_t>(&any))
        return json(*n);
    if(const auto* c = std::any_cast<const char*>(&any))
        return json(std::string(*c));

    const auto v1 = containertoJson<std::any>(any);
    if(v1.has_value())
        return v1;
    const auto v2 = containertoJson<int>(any);
    if(v2.has_value())
        return v2;
    const auto v3 = containertoJson<double>(any);
    if(v3.has_value())
        return v3;
    const auto v4 = containertoJson<bool>(any);
    if(v4.has_value())
        return v4;
    const auto v5 = containertoJson<std::string>(any);
    if(v5.has_value())
        return v5;
    const auto v6 = containertoJson<std::nullptr_t>(any);
    if(v6.has_value())
        return v6;
    const auto v7 = containertoJson<const char*>(any);
    if(v7.has_value())
        return v7;
    return GempyreUtils::make_error<json>("Invalid value:", any.type().name());
}

GempyreUtils::Result<std::string> GempyreUtils::to_json_string(const std::any& any, JsonMode mode) {
    const auto value = anyToJson(any);
    const auto indent = mode == JsonMode::Compact ? -1 : 1;
    if(!value.has_value())
        return GempyreUtils::make_error<std::string>(value.error());
    return value->dump(indent);
}

template <typename T>
GempyreUtils::Result<std::any> make_map(const json& j) {
    T map;
    if constexpr (std::is_same_v<T, std::unordered_map<std::string, std::any>>)
        map.reserve(j.size());
    for( auto it = j.begin(); it != j.end(); ++it) {
        const auto o = jsonToAny(it.value(), GempyreUtils::MapType::UnorderedMap);
        if(!o.has_value())
            return GempyreUtils::make_error<std::any>("Bad object");
        map.emplace(it.key(), o.value());
    }
    return std::make_any<T> (map);
}

static GempyreUtils::Result<std::any> jsonToAny(const json& j, GempyreUtils::MapType map_type) {
    //if(j.empty())
    //    return GempyreUtils::make_error<std::any>("Empty");
    if(j.is_null())
        return std::make_any<std::nullptr_t>(nullptr);
    if(j.is_boolean())
        return std::make_any<bool>(j.get<bool>());
    if(j.is_number_integer())
        return std::make_any<int>(j.get<int>());
    if(j.is_number())
        return std::make_any<double>(j.get<double>());
    if(j.is_string())
        return std::make_any<std::string>(j.get<std::string>());
    if(j.is_object()) {
        switch (map_type) {
        case  GempyreUtils::MapType::UnorderedMap:
            return make_map<std::unordered_map<std::string, std::any>>(j);
        case GempyreUtils::MapType::Map:
            return make_map<std::map<std::string, std::any>>(j);
        }
    }  
    if(j.is_array()) {
        std::vector<std::any> vec;
        vec.reserve(j.size());
        for( auto it = j.begin(); it != j.end(); ++it) {
            const auto o = jsonToAny(it.value(), GempyreUtils::MapType::UnorderedMap);
            if(!o.has_value())
                return GempyreUtils::make_error<std::any>("Bad array");
            vec.push_back(o.value());
        }
        return std::make_any<decltype (vec)> (vec);
    }
    return GempyreUtils::make_error<std::any>("Bad value");
}

GempyreUtils::Result<std::any> GempyreUtils::json_to_any(std::string_view str, MapType map_type) {
    return jsonToAny(json::parse(str), map_type);
}

template <typename T, typename M, std::enable_if_t<!std::is_same_v<M, std::vector<std::any>>, int> = 0>
T* next(T* j, const std::string& key) {
    if (const auto jj = std::any_cast<M>(j)) {
            const auto it = jj->find(key);
            if (it != jj->end()) {
                return &(it->second);    
            }
    }
    return nullptr;
}

template <typename T, typename V, std::enable_if_t<std::is_same_v<V, std::vector<std::any>>, int> = 0>
T* next(T* j, const std::string& key) {
    if (const auto jj = std::any_cast<std::vector<std::any>>(j)) {
        const auto index = GempyreUtils::parse<unsigned>(key);
        if(index && *index < jj->size())
            return &jj->at(*index);
        }
    return nullptr;
}


template<typename M>
bool append(std::any* j, const std::string& key, std::any&& val) {
    if (auto jj = std::any_cast<M>(j)) {
        (*jj)[key] = std::move(val);
        return true;    
    }
    return false;
}

template<>
bool append<std::vector<std::any>>(std::any* j, const std::string& key, std::any&& val) {
    if (auto jj = std::any_cast<std::vector<std::any>>(j)) {
        const auto index = GempyreUtils::parse<unsigned>(key);
        if (!index)
            return false;
        const auto i = *index;     
        if (jj->size() <= i)
            jj->resize(i + 1);
        (*jj)[i] = std::move(val);
        return true;    
    }
    return false;
}

template<typename M>
bool remove(std::any* j, const std::string& key) {
    if (auto jj = std::any_cast<M>(j)) {
        auto it = jj->find(key);
        if (it == jj->end())
            return false;
        jj->erase(it);    
        return true;    
    }
    return false;
}

template<>
bool remove<std::vector<std::any>>(std::any* j, const std::string& key) {
    if (auto jj = std::any_cast<std::vector<std::any>>(j)) {
        const auto index = GempyreUtils::parse<unsigned>(key);
        if (!index || *index >= jj->size())
            return false;
        jj->erase(jj->begin() + *index);
        return true;    
    }
    return false;
}

template<typename J, typename I>
GempyreUtils::Result<J*> iterate_path(J* j, I begin, I end) {
    long success_paths = 0;
    for (auto it = begin; it != end; ++it) {
        auto jj = next<J, std::map<std::string, std::any>>(j, *it);
        if (!jj)
            jj = next<J, std::unordered_map<std::string, std::any>>(j, *it);
        if (!jj)
            jj = next<J, std::vector<std::any>>(j, *it);
        if (!jj) {
                return  GempyreUtils::Result<J*>::make_error(GempyreUtils::join(begin, begin + success_paths, "/"));
            }
        j = jj;
        ++success_paths;    
    }
    return j;
}

GempyreUtils::ResultTrue GempyreUtils::set_json_value(std::any& any, std::string_view path, JsonType&& value) {
    auto path_items = GempyreUtils::split(path, '/');
    if (path_items.empty()) {
        return ResultTrue::make_error("");
    }
    const auto value_name = path_items.back();
    
    auto r = iterate_path(&any, path_items.begin(), path_items.end() - 1);
    if(!r) {
        return GempyreUtils::ResultTrue::make_error(r.error());
    }

    auto j = *r;

    std::any any_val = std::visit(overloaded {
        [](std::any&& v) {return v;},
        [](bool v) {return std::make_any<bool>(v);},
        [](int v) {return std::make_any<int>(v);},
        [](double v) {return std::make_any<double>(v);},
        [](std::nullptr_t v) {return std::make_any<std::nullptr_t>(v);},
        [](std::string&& v) {return std::make_any<std::string>(v);},
        [](std::vector<std::any>&& v) {return std::make_any<std::vector<std::any>>(v);},
        [](std::map<std::string, std::any>&& v) {return std::make_any<std::map<std::string, std::any>>(v);},
        [](std::unordered_map<std::string, std::any>&& v) {return std::make_any<std::unordered_map<std::string, std::any>>(v);}},
         std::move(value));

    if (append<std::map<std::string, std::any>>(j, value_name, std::move(any_val)))
        return ResultTrue::ok();

    if (append<std::unordered_map<std::string, std::any>>(j, value_name, std::move(any_val)))
        return ResultTrue::ok();

    if (append<std::vector<std::any>>(j, value_name, std::move(any_val)))
        return ResultTrue::ok();

    return ResultTrue::make_error(std::string{path});
}

GempyreUtils::Result<GempyreUtils::JsonType> GempyreUtils::get_json_value(const std::any& any, std::string_view path) {

    auto path_items = GempyreUtils::split(path, '/');
    const auto r = iterate_path(&any, path_items.begin(), path_items.end());

    if (!r) {
        return GempyreUtils::Result<GempyreUtils::JsonType>::make_error(r.error());
    }

    auto j = *r;

    if (const auto v = std::any_cast<std::nullptr_t>(j))
        return JsonType{*v};

    if (const auto v = std::any_cast<bool>(j))
        return JsonType{*v};

    if (const auto v = std::any_cast<int>(j))
        return JsonType{*v};

    if (const auto v = std::any_cast<double>(j))
        return JsonType{*v};

    if (const auto v = std::any_cast<std::string>(j))
        return JsonType{*v};

    if (const auto v = std::any_cast<std::vector<std::any>>(j))
        return JsonType{*v};                    

    if (const auto v = std::any_cast<std::map<std::string, std::any>>(j))
        return JsonType{*v};            

    if (const auto v = std::any_cast<std::unordered_map<std::string, std::any>>(j))
        return JsonType{*v};            

    return Result<GempyreUtils::JsonType>::make_error(std::string{path});
}

GempyreUtils::ResultTrue GempyreUtils::remove_json_value(std::any& any,  std::string_view path) {
    auto path_items = GempyreUtils::split(path, '/');
    if (path_items.empty()) {
        return ResultTrue::make_error("");
    }
    const auto value_name = path_items.back();

    auto r = iterate_path(&any, path_items.begin(), path_items.end() - 1);

     if(!r) {
        return GempyreUtils::ResultTrue::make_error(r.error());
    }

    auto j = *r;

    if (remove<std::map<std::string, std::any>>(j, value_name))
        return ResultTrue::ok();

    if (remove<std::unordered_map<std::string, std::any>>(j, value_name))
        return ResultTrue::ok();

    if (remove<std::vector<std::any>>(j, value_name))
        return ResultTrue::ok();

    return ResultTrue::make_error(std::string{path});
}

GempyreUtils::ResultTrue GempyreUtils::make_json_path(std::any& any, std::string_view path, const std::function<JsonType (std::string_view, std::string_view)>& f) {
    auto path_items = GempyreUtils::split(path, '/');
    for ( auto it = path_items.begin(); it != (path_items.end() - 1); ++it) {
        const auto fp = GempyreUtils::join(path_items.begin(), it + 1, "/");
        if (!get_json_value(any, fp)) {
            auto item = f(fp, *(it + 1));
            const auto r = set_json_value(any, fp, std::move(item));
            if (!r) {
                return ResultTrue::make_error("Error at " + r.error());
            } 
        }
    }
    return ResultTrue::ok();
}
