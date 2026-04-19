#include <not_implemented.h>
#include <cstddef>
#include <cstring>
#include "../include/allocator_buddies_system.h"

std::mutex& allocator_buddies_system::get_mutex() const
{
    return reinterpret_cast<GlobalMetadata*>(_trusted_memory)->mtx;
}


allocator_buddies_system::GlobalMetadata* allocator_buddies_system::get_global_meta() const 
{
    return reinterpret_cast<GlobalMetadata*>(_trusted_memory);
}


allocator_buddies_system::~allocator_buddies_system()
{
    if (_trusted_memory == nullptr) 
    {
        return;
    }

    auto* meta = get_global_meta();
    auto* parent = meta->parent_allocator;

    size_t total_size = (static_cast<size_t>(1) << meta->max_k) + allocator_metadata_size; 

    meta->~GlobalMetadata();

    if (parent != nullptr)
    {
        parent->deallocate(_trusted_memory, total_size);
    }
}

allocator_buddies_system::allocator_buddies_system(
    allocator_buddies_system &&other) noexcept
    : smart_mem_resource(std::move(other)),
      allocator_test_utils(std::move(other)),
      allocator_with_fit_mode(std::move(other))
{
    if (other._trusted_memory != nullptr) {
        std::lock_guard<std::mutex> lock(other.get_mutex());
        this->_trusted_memory = other._trusted_memory;
        other._trusted_memory = nullptr;
    } else {
        this->_trusted_memory = nullptr;
    }
}

allocator_buddies_system &allocator_buddies_system::operator=(
    allocator_buddies_system &&other) noexcept
{
    if (this == &other) return *this;

    std::unique_lock<std::mutex> lock_this, lock_other;

    if (_trusted_memory) lock_this = std::unique_lock<std::mutex>(get_mutex(), std::defer_lock);
    if (other._trusted_memory) lock_other = std::unique_lock<std::mutex>(other.get_mutex(), std::defer_lock);

    std::lock(lock_this, lock_other);

    if (_trusted_memory != nullptr)
    {
        auto* meta = get_global_meta();
        auto* parent = meta->parent_allocator;
        size_t total_size = (static_cast<size_t>(1) << meta->max_k) + allocator_metadata_size;

        lock_this.unlock(); 

        meta->~GlobalMetadata();

        if (parent != nullptr) parent->deallocate(_trusted_memory, total_size);
    }

    smart_mem_resource::operator=(std::move(other));
    allocator_test_utils::operator=(std::move(other));
    allocator_with_fit_mode::operator=(std::move(other));

    _trusted_memory = other._trusted_memory;

    other._trusted_memory = nullptr;

    return *this;
}

allocator_buddies_system::allocator_buddies_system(
        size_t space_size,
        std::pmr::memory_resource *parent_allocator,
        allocator_with_fit_mode::fit_mode allocate_fit_mode)
{
    unsigned char k = __detail::nearest_greater_k_of_2(space_size);

    if (k < min_k)
    {
        throw std::logic_error("Requested size is too small for Buddy System");
    }


    size_t block_size = static_cast<size_t>(1) << k;

    size_t total_size = block_size + allocator_metadata_size;

    if (parent_allocator == nullptr) {
        parent_allocator = std::pmr::get_default_resource();
    }

    _trusted_memory = parent_allocator->allocate(total_size);

    if (_trusted_memory == nullptr) {
        throw std::bad_alloc();
    }

    auto* meta = new (_trusted_memory) GlobalMetadata();
    meta->dbg_helper = this;
    meta->mode = allocate_fit_mode;
    meta->max_k = k;
    meta->parent_allocator = parent_allocator;

    void* first_block_addr = reinterpret_cast<char*>(_trusted_memory) + allocator_metadata_size;
    auto* first_block_meta = reinterpret_cast<block_metadata*>(first_block_addr);

    first_block_meta->occupied = false;
    first_block_meta->size = k;
    first_block_meta->parent_ptr = this;

}

[[nodiscard]] void *allocator_buddies_system::do_allocate_sm(
    size_t size)
{
    std::lock_guard<std::mutex> lock(get_mutex());
    unsigned char target_k = __detail::nearest_greater_k_of_2(size + sizeof(block_metadata));

    if (target_k < min_k) {
        target_k = min_k;
    }

    if (target_k > get_global_meta()->max_k) {
        throw std::bad_alloc();
    }

    void* found_block = nullptr;
    unsigned char found_size = 0; 

    auto meta = get_global_meta();

    for (auto it = begin(); it != end(); ++it)
    {
        if (!it.occupied() && (it.size() >= target_k))
        {
            if (meta->mode == allocator_with_fit_mode::fit_mode::first_fit)
            {
                found_block = *it;
                found_size = it.size();
                break;
            }

            else if (meta->mode == allocator_with_fit_mode::fit_mode::the_best_fit)
            {
                if (found_block == nullptr || it.size() < found_size)
                {
                    found_block = *it;
                    found_size = it.size();
                }

                if (found_size == target_k) {
                    break;
                }
            }

            else if (meta->mode == allocator_with_fit_mode::fit_mode::the_worst_fit)
            {
                if (found_block == nullptr || it.size() > found_size)
                {
                    found_block = *it;
                    found_size = it.size();
                }
            }
        }
    }

    if (found_block == nullptr) return nullptr;

    // Split
    auto* current_meta = reinterpret_cast<block_metadata*>(found_block);
    while (current_meta->size > target_k)
    {
        current_meta->size--; 

        void* buddy_addr = reinterpret_cast<char*>(found_block) + (static_cast<size_t>(1) << current_meta->size);

        auto* buddy_meta = reinterpret_cast<block_metadata*>(buddy_addr);
        buddy_meta->occupied = false;
        buddy_meta->size = current_meta->size;
        buddy_meta->parent_ptr = _trusted_memory;
    }

    current_meta->occupied = true;
    current_meta->parent_ptr = _trusted_memory;

    return reinterpret_cast<char*>(found_block) + sizeof(block_metadata);
}

void allocator_buddies_system::do_deallocate_sm(void *at)
{
    if (at == nullptr) return;
    std::lock_guard<std::mutex> lock(get_mutex());
    auto* meta = get_global_meta();

    char* memory_start = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata) + sizeof(block_metadata);
    char* memory_end = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata) + (static_cast<size_t>(1) << meta->max_k);

    if (reinterpret_cast<char*>(at) < memory_start || reinterpret_cast<char*>(at) >= memory_end)
    {
        throw std::logic_error("Attempt to free a pointer not belonging to this allocator!");
    }

    void* block_addr = reinterpret_cast<char*>(at) - sizeof(block_metadata);
    auto* current_meta = reinterpret_cast<block_metadata*>(block_addr);

    if (current_meta->parent_ptr != _trusted_memory) {
        throw std::invalid_argument("This block was allocated by another pool or instance!");
    }

    current_meta->occupied = false;

    void* blocks_start = reinterpret_cast<char*>(_trusted_memory) + allocator_metadata_size;
    unsigned char max_k = meta->max_k;

    void* blocks_end = reinterpret_cast<char*>(blocks_start) + (static_cast<size_t>(1) << max_k);

    while (current_meta->size < max_k)
    {
        size_t relative_addr = reinterpret_cast<char*>(block_addr) - reinterpret_cast<char*>(blocks_start);

        size_t buddy_relative_addr = relative_addr ^ (static_cast<size_t>(1) << current_meta->size);
        void* buddy_addr = reinterpret_cast<char*>(blocks_start) + buddy_relative_addr;

        if (buddy_addr < blocks_start || buddy_addr >= blocks_end)
        {
            break;
        }

        auto* buddy_meta = reinterpret_cast<block_metadata*>(buddy_addr);

        if (buddy_meta->occupied || buddy_meta->size != current_meta->size)
        {
            break;
        }

        if (buddy_addr < block_addr)
        {
            block_addr = buddy_addr;
            current_meta = buddy_meta;
        }

        current_meta->size++;
    }
}



bool allocator_buddies_system::do_is_equal(const std::pmr::memory_resource &other) const noexcept
{
    return this == &other;
}

inline void allocator_buddies_system::set_fit_mode(
    allocator_with_fit_mode::fit_mode mode)
{
    if (_trusted_memory == nullptr)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(get_mutex());

    get_global_meta()->mode = mode;
}


std::vector<allocator_test_utils::block_info> allocator_buddies_system::get_blocks_info() const noexcept
{
    std::lock_guard<std::mutex> lock(get_mutex());

    return get_blocks_info_inner();
}

std::vector<allocator_test_utils::block_info> allocator_buddies_system::get_blocks_info_inner() const
{
    std::vector<allocator_test_utils::block_info> result;
    for (auto it = begin(); it != end(); ++it)
    {
        bool is_occupied = it.occupied();
        size_t b_size = static_cast<size_t>(1) << it.size();
        result.push_back({ b_size, is_occupied });
    }
    return result;
}

allocator_buddies_system::buddy_iterator allocator_buddies_system::begin() const noexcept
{
    if (_trusted_memory == nullptr) 
    {
        return buddy_iterator(nullptr);
    }

    void* first_block_addr = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);

    return buddy_iterator(first_block_addr);
}

allocator_buddies_system::buddy_iterator allocator_buddies_system::end() const noexcept
{
    if (_trusted_memory == nullptr) 
    {
        return buddy_iterator(nullptr);
    }

    auto* meta = get_global_meta();

    char* blocks_start = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);

    size_t total_blocks_size = static_cast<size_t>(1) << meta->max_k;

    void* last_byte_addr = blocks_start + total_blocks_size;

    return buddy_iterator(last_byte_addr);
}

bool allocator_buddies_system::buddy_iterator::operator==(const allocator_buddies_system::buddy_iterator &other) const noexcept
{
    return this->_block == other._block;
}

bool allocator_buddies_system::buddy_iterator::operator!=(const allocator_buddies_system::buddy_iterator &other) const noexcept
{
    return !(*this == other);
}

allocator_buddies_system::buddy_iterator &allocator_buddies_system::buddy_iterator::operator++() & noexcept
{
    auto* meta = reinterpret_cast<block_metadata*>(_block);

    size_t jump_size = static_cast<size_t>(1) << meta->size;

    _block = reinterpret_cast<char*>(_block) + jump_size;

    return *this;
}

allocator_buddies_system::buddy_iterator allocator_buddies_system::buddy_iterator::operator++(int n)
{
    buddy_iterator temp = *this;

    ++(*this);

    return temp;
}

size_t allocator_buddies_system::buddy_iterator::size() const noexcept
{
    auto* meta = reinterpret_cast<block_metadata*>(_block);

    return meta->size;
}

bool allocator_buddies_system::buddy_iterator::occupied() const noexcept
{
    auto* meta = reinterpret_cast<block_metadata*>(_block);

    return meta->occupied;
}

void *allocator_buddies_system::buddy_iterator::operator*() const noexcept
{
    return _block;
}

allocator_buddies_system::buddy_iterator::buddy_iterator(void *start)
    : _block(start)
{
    
}

allocator_buddies_system::buddy_iterator::buddy_iterator()
    : _block(nullptr)
{
    
}
