#include <not_implemented.h>
#include "../include/allocator_boundary_tags.h"


allocator_boundary_tags::GlobalMetadata* allocator_boundary_tags::get_meta() const {
    return reinterpret_cast<GlobalMetadata*>(_trusted_memory);
}


std::mutex& allocator_boundary_tags::get_mutex() const {
    return get_meta()->mtx;
}

size_t& allocator_boundary_tags::get_pool_size() const {
    return get_meta()->pool_size;
}

std::pmr::memory_resource*& allocator_boundary_tags::get_parent_allocator() const {
    return get_meta()->parent_allocator;
}

allocator_boundary_tags::~allocator_boundary_tags()
{
    if (_trusted_memory == nullptr) {
        return;
    }

    auto& parent = get_parent_allocator();
    auto& mtx = get_mutex();
    auto pool_size = get_pool_size();

    mtx.~mutex();

    size_t total_size = sizeof(GlobalMetadata) + pool_size;
    if (parent != nullptr) {
        parent->deallocate(_trusted_memory, total_size);
    }
    _trusted_memory = nullptr;
}

allocator_boundary_tags::allocator_boundary_tags(
    allocator_boundary_tags &&other) noexcept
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

allocator_boundary_tags &allocator_boundary_tags::operator=(
    allocator_boundary_tags &&other) noexcept
{
    if (this == &other)
    {
        return *this;
    }

    std::unique_lock<std::mutex> lock_this, lock_other;

    if (_trusted_memory) lock_this = std::unique_lock<std::mutex>(get_mutex(), std::defer_lock);
    if (other._trusted_memory) lock_other = std::unique_lock<std::mutex>(other.get_mutex(), std::defer_lock);

    std::lock(lock_this, lock_other);

    if (_trusted_memory != nullptr) {
        size_t total_size = sizeof(GlobalMetadata) + get_pool_size();
        if (lock_this.owns_lock()) {
            lock_this.unlock();
        }
        get_parent_allocator()->deallocate(_trusted_memory, total_size);
    }

    smart_mem_resource::operator=(std::move(other));
    allocator_test_utils::operator=(std::move(other));
    allocator_with_fit_mode::operator=(std::move(other));

    _trusted_memory = other._trusted_memory;
    other._trusted_memory = nullptr;

    return *this;
}


/** If parent_allocator* == nullptr you should use std::pmr::get_default_resource()
 */
allocator_boundary_tags::allocator_boundary_tags(
        size_t space_size,
        std::pmr::memory_resource *parent_allocator,
        allocator_with_fit_mode::fit_mode allocate_fit_mode)
{
    if (parent_allocator == nullptr) {
        parent_allocator = std::pmr::get_default_resource();
    }

    size_t total_size = sizeof(GlobalMetadata) + space_size;

    _trusted_memory = parent_allocator->allocate(total_size);
    if (_trusted_memory == nullptr) {
        throw std::bad_alloc();
    }
    
    auto* meta = get_meta();
    meta->parent_allocator = parent_allocator;
    meta->mode = allocate_fit_mode;
    meta->pool_size = space_size;
    meta->first_occupied_block = nullptr;
    meta->logger_ptr = nullptr;

    new (&meta->mtx) std::mutex();
}

[[nodiscard]] void *allocator_boundary_tags::do_allocate_sm(
    size_t size)
{
    std::lock_guard<std::mutex> lock(get_mutex());

    GlobalMetadata* meta = get_meta();
    size_t total_needed = sizeof(BlockHeader) + size;

    void* start_pool = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);
    void* end_pool = reinterpret_cast<char*>(start_pool) + meta->pool_size;

    void* best_block_address = nullptr;
    size_t best_block_size = 0;
    BlockHeader* prev_new = nullptr;

    void* first_free_end = (meta->first_occupied_block != nullptr) ? meta->first_occupied_block : end_pool;
    size_t curr_free_size = reinterpret_cast<char*>(first_free_end) - reinterpret_cast<char*>(start_pool);

    if (curr_free_size >= total_needed) {
        best_block_address = start_pool;
        best_block_size = curr_free_size;
        prev_new = nullptr;
    }

    if (!(meta->mode == fit_mode::first_fit && best_block_address != nullptr)) {
        BlockHeader* curr = reinterpret_cast<BlockHeader*>(meta->first_occupied_block);
        while (curr != nullptr) {
            void* free_start = reinterpret_cast<char*>(curr) + curr->size + sizeof(BlockHeader);
            void* free_end = (curr->next_occupied != nullptr) ? curr->next_occupied : end_pool;
            
            if (free_end > free_start) {
                size_t free_size = reinterpret_cast<char*>(free_end) - reinterpret_cast<char*>(free_start);
                if (free_size >= total_needed) {
                    if (meta->mode == fit_mode::first_fit) {
                        best_block_address = free_start;
                        best_block_size = free_size;
                        prev_new = curr;
                        break;
                    }
                    if (best_block_address == nullptr || 
                       (meta->mode == fit_mode::the_best_fit && free_size < best_block_size) ||
                       (meta->mode == fit_mode::the_worst_fit && free_size > best_block_size)) 
                    {
                        best_block_address = free_start;
                        best_block_size = free_size;
                        prev_new = curr;
                    }
                }
            }
            curr = reinterpret_cast<BlockHeader*>(curr->next_occupied);
        }
    }

    if (best_block_address == nullptr) throw std::bad_alloc();

    size_t final_payload_size = size;
    if (best_block_size < total_needed + sizeof(BlockHeader)) {
        final_payload_size = best_block_size - sizeof(BlockHeader);
    }

    auto* new_header = reinterpret_cast<BlockHeader*>(best_block_address);
    new_header->size = final_payload_size; 
    new_header->parent_ptr = _trusted_memory;


    // втсавка в двусвязный сп
    if (prev_new == nullptr) {
        new_header->prev_occupied = nullptr;
        new_header->next_occupied = meta->first_occupied_block;
        if (meta->first_occupied_block)
            reinterpret_cast<BlockHeader*>(meta->first_occupied_block)->prev_occupied = new_header;
        meta->first_occupied_block = new_header;
    } else {
        new_header->prev_occupied = prev_new;
        new_header->next_occupied = prev_new->next_occupied;
        if (prev_new->next_occupied)
            reinterpret_cast<BlockHeader*>(prev_new->next_occupied)->prev_occupied = new_header;
        prev_new->next_occupied = new_header;
    }

    return reinterpret_cast<char*>(new_header) + sizeof(BlockHeader);
}

void allocator_boundary_tags::do_deallocate_sm(
    void *at)
{
    if (at == nullptr) {
        return;
    }

    std::lock_guard<std::mutex> lock(get_mutex());
    GlobalMetadata* meta = get_meta();

    auto* header = reinterpret_cast<BlockHeader*>(reinterpret_cast<char*>(at) - sizeof(BlockHeader));

    void* pool_start = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);
    void* pool_end = reinterpret_cast<char*>(pool_start) + meta->pool_size;

    if (reinterpret_cast<void*>(header) < pool_start || reinterpret_cast<void*>(header) >= pool_end) {
        throw std::invalid_argument("Pointer does not belong to this allocator");
    }

    if (header->parent_ptr != _trusted_memory) {
        throw std::invalid_argument("This block was allocated by another pool or instance!");
    }

    // удаление из двусвязного списка занятых блоков
    if (header->prev_occupied != nullptr) {
        reinterpret_cast<BlockHeader*>(header->prev_occupied)->next_occupied = header->next_occupied;
    }
    else {
        meta->first_occupied_block = header->next_occupied;
    }

    if (header->next_occupied != nullptr) {
        reinterpret_cast<BlockHeader*>(header->next_occupied)->prev_occupied = header->prev_occupied;
    }
}

inline void allocator_boundary_tags::set_fit_mode(
    allocator_with_fit_mode::fit_mode mode)
{
    std::lock_guard<std::mutex> lock(get_mutex());

    GlobalMetadata* meta = get_meta();

    meta->mode = mode;
}


std::vector<allocator_test_utils::block_info> allocator_boundary_tags::get_blocks_info() const
{
    std::lock_guard<std::mutex> lock(get_mutex());

    return get_blocks_info_inner();
}

allocator_boundary_tags::boundary_iterator allocator_boundary_tags::begin() const noexcept
{
    return boundary_iterator(_trusted_memory);
}

allocator_boundary_tags::boundary_iterator allocator_boundary_tags::end() const noexcept
{
    return boundary_iterator();
}

std::vector<allocator_test_utils::block_info> allocator_boundary_tags::get_blocks_info_inner() const
{
    std::vector<allocator_test_utils::block_info> result;
    for (auto it = begin(); it != end(); ++it)
    {
        result.push_back({it.size(), it.occupied()});
    }
    return result;
}


bool allocator_boundary_tags::do_is_equal(const std::pmr::memory_resource &other) const noexcept
{
    return this == &other;
}

bool allocator_boundary_tags::boundary_iterator::operator==(
        const allocator_boundary_tags::boundary_iterator &other) const noexcept
{
    if (_occupied_ptr == nullptr && other._occupied_ptr == nullptr) return true;
    return _occupied_ptr == other._occupied_ptr && _occupied == other._occupied;
}

bool allocator_boundary_tags::boundary_iterator::operator!=(
        const allocator_boundary_tags::boundary_iterator & other) const noexcept
{
    return !(*this == other);
}

allocator_boundary_tags::boundary_iterator &allocator_boundary_tags::boundary_iterator::operator++() & noexcept
{
    if (_occupied_ptr == nullptr || _trusted_memory == nullptr) return *this;

    GlobalMetadata* meta = reinterpret_cast<GlobalMetadata*>(_trusted_memory);
    void* pool_start = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);
    void* pool_end = reinterpret_cast<char*>(pool_start) + meta->pool_size;

    if (_occupied)
    {
        auto* header = reinterpret_cast<BlockHeader*>(_occupied_ptr);
        void* physical_end = reinterpret_cast<char*>(_occupied_ptr) + header->size + sizeof(BlockHeader);

        if (physical_end >= pool_end) {
            _occupied_ptr = nullptr;
            _occupied = false;
        }
        else if (header->next_occupied == physical_end) {
            _occupied_ptr = header->next_occupied;
            _occupied = true;
        }
        else {
            _occupied_ptr = physical_end;
            _occupied = false;
        }
    }
    else
    {
        BlockHeader* search = reinterpret_cast<BlockHeader*>(meta->first_occupied_block);
        while (search != nullptr && reinterpret_cast<void*>(search) <= _occupied_ptr)
        {
            search = reinterpret_cast<BlockHeader*>(search->next_occupied);
        }
        
        if (search == nullptr) {
            _occupied_ptr = nullptr;
            _occupied = false;
        } else {
            _occupied_ptr = search;
            _occupied = true;
        }
    }
    return *this;
}

allocator_boundary_tags::boundary_iterator &allocator_boundary_tags::boundary_iterator::operator--() & noexcept
{
    GlobalMetadata* meta = reinterpret_cast<GlobalMetadata*>(_trusted_memory);
    void* pool_start = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);

    if (_occupied_ptr == pool_start) {
        return *this;
    }

    if (_occupied)
    {
        // Мы сейчас в ЗАНЯТОМ БЛОКЕ
        auto* header = reinterpret_cast<BlockHeader*>(_occupied_ptr);
        
        if (header->prev_occupied == nullptr)
        {
            _occupied_ptr = pool_start;
            _occupied = false;
        }
        else
        {
            auto* prev = reinterpret_cast<BlockHeader*>(header->prev_occupied);
            void* prev_physical_end = reinterpret_cast<char*>(prev) + prev->size + sizeof(BlockHeader);

            if (prev_physical_end == _occupied_ptr)
            {
                _occupied_ptr = prev;
                _occupied = true;
            }
            else
            {
                _occupied_ptr = prev_physical_end;
                _occupied = false;
            }
        }
    }
    else
    {
        // сейчас в ДЫРКЕ
        BlockHeader* curr = reinterpret_cast<BlockHeader*>(meta->first_occupied_block);
        BlockHeader* block_before_gap = nullptr;

        while (curr != nullptr)
        {
            void* curr_end = reinterpret_cast<char*>(curr) + curr->size + sizeof(BlockHeader);
            if (curr_end == _occupied_ptr)
            {
                block_before_gap = curr;
                break;
            }
            curr = reinterpret_cast<BlockHeader*>(curr->next_occupied);
        }

        if (block_before_gap != nullptr)
        {
            _occupied_ptr = block_before_gap;
            _occupied = true;
        }
        else
        {
            _occupied_ptr = pool_start;
            _occupied = false;
        }
    }

    return *this;
}

allocator_boundary_tags::boundary_iterator allocator_boundary_tags::boundary_iterator::operator++(int n)
{
    boundary_iterator temp = *this;
    ++(*this);
    return temp;
}

allocator_boundary_tags::boundary_iterator allocator_boundary_tags::boundary_iterator::operator--(int n)
{
    boundary_iterator temp = *this;
    --(*this);
    return temp;
}

size_t allocator_boundary_tags::boundary_iterator::size() const noexcept
{
    if (_occupied_ptr == nullptr || _trusted_memory == nullptr) return 0;

    if (_occupied) {
        return reinterpret_cast<BlockHeader*>(_occupied_ptr)->size + sizeof(BlockHeader);
    } else {
        GlobalMetadata* meta = reinterpret_cast<GlobalMetadata*>(_trusted_memory);
        void* pool_start = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);
        void* pool_end = reinterpret_cast<char*>(pool_start) + meta->pool_size;

        BlockHeader* next = reinterpret_cast<BlockHeader*>(meta->first_occupied_block);
        while (next != nullptr && reinterpret_cast<void*>(next) <= _occupied_ptr) {
            next = reinterpret_cast<BlockHeader*>(next->next_occupied);
        }
        
        void* gap_end = (next != nullptr) ? reinterpret_cast<void*>(next) : pool_end;
        return reinterpret_cast<char*>(gap_end) - reinterpret_cast<char*>(_occupied_ptr);
    }
}

bool allocator_boundary_tags::boundary_iterator::occupied() const noexcept
{
    return _occupied;
}

void* allocator_boundary_tags::boundary_iterator::operator*() const noexcept
{
    if (_occupied) {
        return reinterpret_cast<char*>(_occupied_ptr) + sizeof(BlockHeader);
    }
    return _occupied_ptr;
}

allocator_boundary_tags::boundary_iterator::boundary_iterator()
{
    _occupied_ptr = nullptr;
    _occupied = false;
    _trusted_memory = nullptr;
}

allocator_boundary_tags::boundary_iterator::boundary_iterator(void *trusted)
{
    _trusted_memory = trusted;
    if (_trusted_memory == nullptr) {
        _occupied_ptr = nullptr;
        _occupied = false;
        return;
    }

    GlobalMetadata* meta = reinterpret_cast<GlobalMetadata*>(_trusted_memory);
    void* pool_start = reinterpret_cast<char*>(_trusted_memory) + sizeof(GlobalMetadata);
    _occupied_ptr = pool_start;

    if (meta->first_occupied_block == _occupied_ptr) {
        _occupied = true;
    } else {
        _occupied = false;
        if (meta->pool_size == 0) _occupied_ptr = nullptr;
    }
}

void *allocator_boundary_tags::boundary_iterator::get_ptr() const noexcept
{
    return _occupied_ptr;
}


// .\allocator\allocator_boundary_tags\tests\Debug\sys_prog_allctr_allctr_bndr_tgs_tests.exe
