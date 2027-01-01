#include "./delay.h"
#include "./selection.h"

#include <stdexcept>


namespace
{
    using namespace std::chrono_literals;
    using namespace locality;

    void check_percentiles()
    {
        delays first, second;
        for (std::size_t i = 1; i <= 998; ++i)
            (i % 2 ? first : second).record(i * 1us);
        first.record(100ms);
        second.record(50ms + 1ns);
        first.merge(second);
        if (first.count() != 1000 || first.percentile(500) != 500 || first.percentile(990) != 990 ||
            first.percentile(999) != 50'001 || first.maximum() != 100'000'000)
            throw std::logic_error("Incorrect pooled rank, rounding or tail");
    }

    // Keep ID 0 hot. No other thread is searching the second range.
    std::size_t first_service(std::string_view policy)
    {
        bcpp::concurrency::signal_set<1> set{1024};
        selection search{policy, 0, 512};
        set.set(signal_id{0});
        set.set(signal_id{512});
        for (std::size_t i = 1; i <= 256; ++i)
        {
            auto id = set.select(search.next());
            if (id == signal_id{512})
                return i;
            if (id != signal_id{0} || not set.set(id))
                throw std::logic_error("Expected a continuously busy first range");
        }
        signal_id hint{512};
        if (set.select(hint) != signal_id{512})
            throw std::logic_error("Unserved ID disappeared");
        return 0;
    }
}


int main()
{
    check_percentiles();
    if (first_service("follow") != 2 || first_service("prefer") != 0 || first_service("scan") != 128)
        throw std::logic_error("Unexpected service with one absent selector");
}
