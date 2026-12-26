// Python bindings. `disambiguate_me.fast` wraps them.

#include <nanobind/nanobind.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/tuple.h>
#include <nanobind/stl/vector.h>

#include <memory>
#include <tuple>

#include "decision.hpp"
#include "model.hpp"
#include "person.hpp"

namespace nb = nanobind;
using namespace core;

namespace {

// Many people next to each other in memory, for large comparisons.
struct People {
    std::vector<Person> all;
};

using Shared = std::shared_ptr<const Model>;

// Valid as long as the Python text lives.
std::string_view view(nb::handle text) {
    if (!PyUnicode_Check(text.ptr())) throw nb::type_error("a text is needed here");
    Py_ssize_t size = 0;
    const char* data = PyUnicode_AsUTF8AndSize(text.ptr(), &size);
    if (!data) throw nb::python_error();
    return {data, static_cast<size_t>(size)};
}

int32_t year(nb::handle value) {
    long n = PyLong_AsLong(value.ptr());
    if (n == -1 && PyErr_Occurred()) throw nb::python_error();
    if (n < INT32_MIN || n > INT32_MAX) {
        PyErr_SetString(PyExc_OverflowError, "a year does not fit in 32 bits");
        throw nb::python_error();
    }
    return static_cast<int32_t>(n);
}

// Texts that stay alive together with their views.
struct TextList {
    std::vector<nb::object> owners;
    std::vector<std::string_view> all;

    explicit TextList(nb::handle values) {
        for (nb::handle value : nb::iter(values)) {
            all.push_back(view(value));
            owners.push_back(nb::borrow(value));
        }
    }
};

// The names of the fields, made once.
struct Fields {
    PyObject *name, *affiliations, *addresses, *text, *years, *email_domain, *coauthors, *keywords, *topics;
};
Fields fields;

nb::object get(nb::handle object, PyObject* field) {
    PyObject* value = PyObject_GetAttr(object.ptr(), field);
    if (!value) throw nb::python_error();
    return nb::steal(value);
}

// Reads a person (any object with the fields of the contract) or a plain name.
Person read(const Model& model, nb::handle person) {
    if (PyUnicode_Check(person.ptr())) return Person(view(person), model);
    nb::object name = get(person, fields.name);
    Person out(view(name), model);
    for (bool is_address : {false, true}) {
        nb::object places = get(person, is_address ? fields.addresses : fields.affiliations);
        for (nb::handle place : nb::iter(places)) {
            nb::object text = get(place, fields.text), all_years = get(place, fields.years);
            Person::Years years;
            for (nb::handle value : nb::iter(all_years)) years.push_back(year(value));
            if (is_address)
                out.add_address(view(text), years, model);
            else
                out.add_affiliation(view(text), years, model);
        }
    }
    nb::object domain = get(person, fields.email_domain);
    if (PyUnicode_Check(domain.ptr())) out.set_domain(view(domain), model);
    TextList coauthors(get(person, fields.coauthors));
    // `topics` is the old name of the field. Each field is asked for once: it may be a property.
    nb::object keywords = nb::steal(PyObject_GetAttr(person.ptr(), fields.keywords));
    if (!keywords.is_valid()) {
        PyErr_Clear();
        keywords = get(person, fields.topics);
    }
    TextList topics(keywords);
    if (!coauthors.all.empty() || !topics.all.empty()) out.set_work(coauthors.all, topics.all, model);
    out.finish();
    return out;
}

const Person& prepared(nb::handle value) {
    const Person* person = nullptr;
    if (!nb::try_cast(value, person) || !person) throw nb::type_error("a prepared person is needed here");
    return *person;
}

std::vector<double> log_odds_of(const Shared& model, const Person& target, const nb::list& options) {
    std::vector<double> out;
    out.reserve(nb::len(options));
    for (nb::handle option : options) out.push_back(target.score(prepared(option), *model));
    return out;
}

// Bytes of `n` rows of `size` values, still to be filled.
template <class T>
std::pair<nb::bytes, T*> room_for(size_t n, size_t size) {
    if (size > 0 && n > static_cast<size_t>(PY_SSIZE_T_MAX) / sizeof(T) / size) throw std::bad_alloc();
    PyObject* bytes = PyBytes_FromStringAndSize(nullptr, static_cast<Py_ssize_t>(n * size * sizeof(T)));
    if (!bytes) throw nb::python_error();
    return {nb::steal<nb::bytes>(bytes), reinterpret_cast<T*>(PyBytes_AsString(bytes))};
}

// One row of 64-bit floats for each option.
template <size_t SIZE, class F>
nb::bytes rows(const nb::list& options, F&& row_of) {
    auto [bytes, to] = room_for<double>(nb::len(options), SIZE);
    for (nb::handle option : options) {
        std::array<double, SIZE> row = row_of(prepared(option));
        std::memcpy(to, row.data(), sizeof(row));
        to += SIZE;
    }
    return bytes;
}

struct Core {
    Shared model;
};

}  // namespace

NB_MODULE(disambiguate_cpp, m) {
    for (auto [field, name] : {std::pair(&fields.name, "name"), {&fields.affiliations, "affiliations"},
                               {&fields.addresses, "addresses"}, {&fields.text, "text"}, {&fields.years, "years"},
                               {&fields.email_domain, "email_domain"}, {&fields.coauthors, "coauthors"},
                               {&fields.keywords, "keywords"}, {&fields.topics, "topics"}})
        if (!(*field = PyUnicode_InternFromString(name))) throw nb::python_error();
    nb::list facts;
    for (std::string_view fact : FACTS) {
        std::string name(fact);
        for (char& c : name) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        facts.append(name);
    }
    m.attr("FACTS") = facts;
    m.def("hash_word", [](nb::str word) {
        uint64_t h = hash(view(word));
        return std::pair(key(h), static_cast<uint8_t>(h >> 32));
    }, nb::arg("word"), "The key of a folded word or phrase in the model file: 32 bits and 8 more.");

    nb::class_<Person>(m, "Prepared", nb::is_final(), "One person, ready to be compared.")
        .def("__sizeof__", &Person::bytes, "Memory in bytes.");
    nb::class_<People>(m, "People", nb::is_final(), "Many people next to each other in memory, for large comparisons.")
        .def("__len__", [](const People& p) { return p.all.size(); })
        .def("__sizeof__", [](const People& p) {
            size_t sum = 0;
            for (auto& person : p.all) sum += person.bytes();
            return sum;
        });

    nb::class_<Core>(m, "Core", nb::is_final())
        .def("__init__", [](Core* self, nb::bytes data) {
            new (self) Core{std::make_shared<const Model>(std::string_view(data.c_str(), data.size()))};
        }, nb::arg("data"))
        .def("prepare", [](const Core& c, nb::handle person) { return read(*c.model, person); }, nb::arg("person"),
             "Reads a person (any object with the fields of the contract) or a plain name.")
        .def("prepare_all", [](const Core& c, nb::handle people) {
            People out;
            for (nb::handle person : nb::iter(people)) out.all.push_back(read(*c.model, person));
            return out;
        }, nb::arg("people"))
        .def("log_odds", [](const Core& c, const Person& target, const Person& option) { return target.score(option, *c.model); },
             "Log-odds of a match at even odds.")
        .def("score", [](const Core& c, const Person& target, const Person& option) {
            return 1.0 / (1.0 + std::exp(-target.score(option, *c.model)));
        }, "The match score, from 0 to 1.")
        .def("log_odds_of", [](const Core& c, const Person& target, nb::list options) { return log_odds_of(c.model, target, options); },
             nb::arg("target"), nb::arg("options"), "Log-odds of every option, in order.")
        .def("decide", [](const Core& c, const Person& target, nb::list options) {
            if (nb::len(options) == 0) throw nb::value_error("there are no options");
            const Model& model = *c.model;
            Decision d = decide(log_odds_of(c.model, target, options), model.option_prior_odds, model.temperature, model.crowding);
            return std::pair(d.leading, d.confidence);
        }, nb::arg("target"), nb::arg("options"),
             "Weighs the options against each other and against somebody who is not listed. Returns the positions of the leading\n"
             "options (none: somebody who is not listed, two or more: a tie) and the confidence.")
        .def("matrix", [](const Core& c, const People& targets, const People& options) {
            auto [bytes, to] = room_for<float>(targets.all.size(), options.all.size());
            {
                nb::gil_scoped_release free;  // no Python object may be touched in here
                for (auto& target : targets.all)
                    for (auto& option : options.all) *to++ = static_cast<float>(target.score(option, *c.model));
            }
            return bytes;
        }, nb::arg("targets"), nb::arg("options"),
             "Log-odds of every pair as 32-bit floats, row by row, like `rapidfuzz.process.cdist`.")
        .def("evidence", [](const Core& c, const Person& target, const Person& option) {
            Evidence e = target.evidence(option, *c.model);
            return std::tuple(e.name, e.place, e.work);
        }, nb::arg("target"), nb::arg("option"), "Evidence for name, place and work, or `None` for a missing block.")
        .def("facts", [](const Core&, const Person& target, nb::list options) {
            return rows<N>(options, [&](const Person& option) { return target.facts(option).values; });
        }, nb::arg("target"), nb::arg("options"),
             "Every fact about every option as 64-bit floats, one row for each option. The facts of a missing block are NaN.")
        .def("reader_facts", [](const Core& c, const Person& target, nb::list options) {
            return rows<R>(options, [&](const Person& option) { return target.read_facts(option, *c.model); });
        }, nb::arg("target"), nb::arg("options"),
             "What the text reader says about every option, one row of six 64-bit floats for each. NaN is unknown.")
        .def("natural_case", [](const Core& c, nb::str name) {
            std::string_view text = view(name);
            return natural_case(text, *c.model).value_or(std::string(text));
        }, nb::arg("name"), "The name as the parser reads it: \"ADA HOLT\" as \"Ada Holt\".")
        .def("__sizeof__", [](const Core& c) { return c.model->bytes(); }, "Memory of the tables, the trees and the reader in bytes.")
        .def_prop_ro("option_prior_odds", [](const Core& c) { return c.model->option_prior_odds; })
        .def_prop_ro("temperature", [](const Core& c) { return c.model->temperature; })
        .def_prop_ro("crowding", [](const Core& c) { return c.model->crowding; });
}
