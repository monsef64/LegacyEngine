// Manual DOM allocator exercise: actual container/value backing, not string capacity.
#include "memory/staging_reservation.hpp"
#include "project/json_io.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    const auto initial = budget.usage(LowMemory::Tag::Documents);
    {
        Json document = {{"array", {1, 2, 3}}, {"object", {{"enabled", true}}}, {"name", "asset"}};
        Json::binary_t payload;
        payload.resize(4096);
        auto binary = Json::binary(std::move(payload));
        assert(binary.get_binary().size() == 4096);
        assert(budget.usage(LowMemory::Tag::Documents).current > initial.current + 4096);
        const auto live = budget.current();
        auto copy = document;
        assert(copy == document && budget.current() > live);
        const auto copied = budget.current();
        Json moved = std::move(copy);
        assert(copy.is_null() && moved == document && budget.current() == copied);
        const auto text = document.dump();
        assert(Json::parse(text) == document);
        assert(parseJson(text) == document);
        {
            std::istringstream input(text);
            assert(readJsonText(input, text.size()) == document);
        }
        {
            std::istringstream input(text);
            bool oversized = false;
            try {
                readJsonText(input, text.size() - 1);
            } catch (const std::length_error&) {
                oversized = true;
            }
            assert(oversized);
        }

        {
            LowMemory::StagingReservation pressure;
            pressure.reserve(budget.usage(LowMemory::Tag::Staging).limit);
            bool deferred = false;
            try {
                parseJson(text);
            } catch (const ResourceBudget::Deferred&) {
                deferred = true;
            }
            assert(deferred);
            std::istringstream input(text);
            deferred = false;
            try {
                readJsonText(input, text.size());
            } catch (const ResourceBudget::Deferred&) {
                deferred = true;
            }
            assert(deferred);
        }
        {
            const std::string tooLarge(budget.usage(LowMemory::Tag::Staging).limit / 16, ' ');
            std::istringstream input(tooLarge);
            bool oversized = false;
            const auto before = budget.current();
            try {
                readJsonText(input, tooLarge.size());
            } catch (const std::length_error&) {
                oversized = true;
            }
            assert(oversized && budget.current() == before);
        }
        bool invalid = false;
        try {
            parseJson("{invalid");
        } catch (const std::runtime_error&) {
            invalid = true;
        }
        assert(invalid);
        const auto bytes = Json::to_cbor(document);
        assert(Json::from_cbor(bytes) == document);
        // A failed new node allocation must leave an existing scalar unchanged.
        Json stable = 42;
        const auto used = budget.usage(LowMemory::Tag::Documents).current;
        const auto remaining = initial.limit - used;
        assert(budget.acquire(LowMemory::Tag::Documents, remaining));
        bool rejected = false;
        try {
            auto object = Json::object();
            (void)object;
        } catch (const std::bad_alloc&) {
            rejected = true;
        }
        budget.release(LowMemory::Tag::Documents, remaining);
        assert(rejected && stable == 42);
        assert(budget.usage(LowMemory::Tag::Documents).current == used);
    }
    const auto after = budget.usage(LowMemory::Tag::Documents);
    assert(budget.current() == baseline && after.blocks == initial.blocks);
    std::cout
        << "DOCUMENT_MEMORY_OK nested DOM copy/move; JSON/CBOR roundtrip; budget exhaustion; clean tracked bytes/blocks\n";
}
