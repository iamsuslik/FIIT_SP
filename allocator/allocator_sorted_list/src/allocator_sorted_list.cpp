#include <not_implemented.h>
#include "../include/allocator_sorted_list.h"
#include <mutex>
#include <new>
#include <stdexcept>
#include <cstring> 

void allocator_sorted_list::swap(allocator_sorted_list &other) noexcept {
    std::swap(_trusted_memory, other._trusted_memory);
}

void allocator_sorted_list::coalesce(BlockHeader* /* block */)
{
    BlockHeader* current = get_free_list_head();
    
    while (current != nullptr && current->next != nullptr) {
        char* current_end = reinterpret_cast<char*>(current) + current->size;

        if (current_end == reinterpret_cast<char*>(current->next)) {
            // Объединяем блоки
            current->size += current->next->size;
            current->next = current->next->next;
        } else {
            current = current->next;
        }
    }
}

// доп функции для доступа к полям 
std::pmr::memory_resource*& allocator_sorted_list::get_parent_allocator() const {
    assert(_trusted_memory != nullptr && "Allocator not initialized (trusted_memory is null)");
    return *reinterpret_cast<std::pmr::memory_resource**>(_trusted_memory);
}

allocator_with_fit_mode::fit_mode& allocator_sorted_list::get_fit_mode() const {
    assert(_trusted_memory != nullptr && "Allocator not initialized (trusted_memory is null)");
    return *reinterpret_cast<allocator_with_fit_mode::fit_mode*>(
        static_cast<char*>(_trusted_memory) + sizeof(std::pmr::memory_resource*)
    );
}

size_t& allocator_sorted_list::get_pool_size() const {
    assert(_trusted_memory != nullptr && "Allocator not initialized (trusted_memory is null)");
    return *reinterpret_cast<size_t*>(
        static_cast<char*>(_trusted_memory) + 
        sizeof(std::pmr::memory_resource*) + 
        sizeof(allocator_with_fit_mode::fit_mode)
    );
}

std::mutex& allocator_sorted_list::get_mutex() const {
    assert(_trusted_memory != nullptr && "Allocator not initialized (trusted_memory is null)");
    return *reinterpret_cast<std::mutex*>(
        static_cast<char*>(_trusted_memory) + 
        sizeof(std::pmr::memory_resource*) + 
        sizeof(allocator_with_fit_mode::fit_mode) + 
        sizeof(size_t)
    );
}

void*& allocator_sorted_list::get_pool_start() const {
    assert(_trusted_memory != nullptr && "Allocator not initialized (trusted_memory is null)");
    return *reinterpret_cast<void**>(
        static_cast<char*>(_trusted_memory) + 
        sizeof(std::pmr::memory_resource*) + 
        sizeof(allocator_with_fit_mode::fit_mode) + 
        sizeof(size_t) + 
        sizeof(std::mutex)
    );
}


allocator_sorted_list::BlockHeader*& allocator_sorted_list::get_free_list_head() const {
    return *reinterpret_cast<BlockHeader**>(
        static_cast<char*>(_trusted_memory) + 
        sizeof(std::pmr::memory_resource*) + 
        sizeof(allocator_with_fit_mode::fit_mode) + 
        sizeof(size_t) + 
        sizeof(std::mutex) + 
        sizeof(void*)
    );
}


// First Fit - поиск первого подходящего блока
allocator_sorted_list::BlockHeader* 
allocator_sorted_list::find_first_fit(size_t needed_size) const {
    BlockHeader* current = get_free_list_head();
    
    while (current != nullptr) {
        if (current->size >= needed_size) {
            return current;
        }
        current = current->next;
    }
    
    return nullptr;
}

// Best Fit - наилучший (наименьший подходящий)
allocator_sorted_list::BlockHeader* 
allocator_sorted_list::find_best_fit(size_t needed_size) const {
    BlockHeader* current = get_free_list_head();
    BlockHeader* best = nullptr;
    size_t best_size = SIZE_MAX;
    
    while (current != nullptr) {
        if (current->size >= needed_size && current->size < best_size) {
            best = current;
            best_size = current->size;
        }
        current = current->next;
    }
    return best;
}

// Worst Fit - наихудший (самый большой)
allocator_sorted_list::BlockHeader* 
allocator_sorted_list::find_worst_fit(size_t needed_size) const {
    BlockHeader* current = get_free_list_head();
    BlockHeader* worst = nullptr;
    size_t worst_size = 0;
    
    while (current != nullptr) {
        if (current->size >= needed_size && current->size > worst_size) {
            worst = current;
            worst_size = current->size;
        }
        current = current->next;
    }
    return worst;
}


void allocator_sorted_list::split_block(BlockHeader* block, size_t first_size) {
    BlockHeader* new_block = reinterpret_cast<BlockHeader*>(
        reinterpret_cast<char*>(block) + first_size
    );

    new_block->size = block->size - first_size;
    new_block->next = block->next;

    block->size = first_size;
    block->next = new_block;
}


void allocator_sorted_list::remove_from_free_list(BlockHeader* block) {
    BlockHeader*& head = get_free_list_head();

    if (head == block) {
        head = block->next;
        block->next = nullptr;
        return;
    }

    BlockHeader* current = head;
    while (current != nullptr && current->next != block) {
        current = current->next;
    }

    if (current != nullptr) {
        current->next = block->next;
        block->next = nullptr;
    }
}

// Вставка блока в список свободных (с сортировкой по адресам)
void allocator_sorted_list::insert_into_free_list(BlockHeader* block) {
    BlockHeader*& head = get_free_list_head();

    if (head == nullptr) {
        head = block;
        block->next = nullptr;
        return;
    }

    if (block < head) {
        block->next = head;
        head = block;
        return;
    }

    BlockHeader* current = head;
    while (current->next != nullptr && current->next < block) {
        current = current->next;
    }

    block->next = current->next;
    current->next = block;
}



allocator_sorted_list::~allocator_sorted_list()
{
    if (_trusted_memory == nullptr) {
        return;
    }

    auto& parent = get_parent_allocator();
    auto& mtx = get_mutex();
    auto pool_size = get_pool_size();

    mtx.~mutex();

    size_t total_size = allocator_metadata_size + pool_size;
    parent->deallocate(_trusted_memory, total_size);

    _trusted_memory = nullptr;
}

allocator_sorted_list::allocator_sorted_list(
    allocator_sorted_list &&other) noexcept
{
    if (other._trusted_memory == nullptr) {
        _trusted_memory = nullptr;
        return;
    }

    _trusted_memory = other._trusted_memory;
    other._trusted_memory = nullptr;
}

allocator_sorted_list &allocator_sorted_list::operator=(allocator_sorted_list &&other) noexcept
{
    if (this == &other) {
        return *this;
    }

    if (_trusted_memory != nullptr) {
        get_mutex().~mutex(); 
        
        size_t total_size = allocator_metadata_size + get_pool_size();
        get_parent_allocator()->deallocate(_trusted_memory, total_size);
    }

    _trusted_memory = other._trusted_memory;
    other._trusted_memory = nullptr;

    return *this;
}

allocator_sorted_list::allocator_sorted_list(
        size_t space_size,
        std::pmr::memory_resource *parent_allocator,
        allocator_with_fit_mode::fit_mode allocate_fit_mode)
{
    if (parent_allocator == nullptr) {
        parent_allocator = std::pmr::get_default_resource();
    }

    space_size = (space_size + alignof(std::max_align_t) - 1) & 
                 ~(alignof(std::max_align_t) - 1);

    size_t total_size = allocator_metadata_size + space_size;
    _trusted_memory = parent_allocator->allocate(total_size);
    
    if (!_trusted_memory) {
        throw std::bad_alloc();
    }
    
    try {
        new (&get_parent_allocator()) std::pmr::memory_resource*(parent_allocator);
        new (&get_fit_mode()) allocator_with_fit_mode::fit_mode(allocate_fit_mode);
        new (&get_pool_size()) size_t(space_size);
        new (&get_mutex()) std::mutex();
        new (&get_pool_start()) void*(static_cast<char*>(_trusted_memory) + allocator_metadata_size);

        BlockHeader* first_block = reinterpret_cast<BlockHeader*>(get_pool_start());
        first_block->size = space_size;
        first_block->next = nullptr;

        BlockHeader*& head = get_free_list_head();
        head = first_block;
    } catch (...) {
        parent_allocator->deallocate(_trusted_memory, total_size);
        _trusted_memory = nullptr;
        throw;
    }
}

[[nodiscard]] void *allocator_sorted_list::do_allocate_sm(
    size_t size)
{
    if (size == 0) {
        throw std::invalid_argument("Allocation size cannot be zero");
    }

    std::lock_guard<std::mutex> lock(get_mutex());

    size_t aligned_size = (size + alignof(std::max_align_t) - 1) & 
                          ~(alignof(std::max_align_t) - 1);
    size_t total_size = aligned_size + sizeof(BlockHeader);

    BlockHeader* selected = nullptr;
    fit_mode current_mode = get_fit_mode();

    switch (current_mode) {
        case fit_mode::first_fit:
            selected = find_first_fit(total_size);
            break;
        case fit_mode::the_best_fit:
            selected = find_best_fit(total_size);
            break;
        case fit_mode::the_worst_fit:
            selected = find_worst_fit(total_size);
            break;
    }

    if (selected == nullptr) {
        throw std::bad_alloc();
    }

    if (selected->size > total_size + sizeof(BlockHeader) + 8) {
        split_block(selected, total_size);
    }

    remove_from_free_list(selected);
    
    void* result = reinterpret_cast<void*>(reinterpret_cast<char*>(selected) + sizeof(BlockHeader));
    
    return result;
}

allocator_sorted_list::allocator_sorted_list(const allocator_sorted_list &other)
{
    // Получаем параметры из оригинала
    std::pmr::memory_resource* parent = other.get_parent_allocator();
    size_t pool_size = other.get_pool_size();
    
    // Выделяем память
    size_t total_size = allocator_metadata_size + pool_size;
    _trusted_memory = parent->allocate(total_size);
    
    if (_trusted_memory == nullptr) {
        throw std::bad_alloc();
    }
    
    try {
        // Копируем данные
        std::memcpy(_trusted_memory, other._trusted_memory, total_size);
        
        // Вычисляем смещение
        ptrdiff_t offset = static_cast<char*>(_trusted_memory) - static_cast<char*>(other._trusted_memory);

        std::mutex& mtx = get_mutex(); 
        mtx.~mutex();
        new (&mtx) std::mutex();

        // 1. pool_start
        void*& pool_start = get_pool_start();
        pool_start = static_cast<char*>(pool_start) + offset;

        // 2. free_head (голова списка)
        BlockHeader*& free_head = get_free_list_head();
        if (free_head != nullptr) {
            free_head = reinterpret_cast<BlockHeader*>(
                reinterpret_cast<char*>(free_head) + offset
            );
        }

        // 3. next в списке свободных
        BlockHeader* current = free_head;
        while (current != nullptr) {
            if (current->next != nullptr) {
                current->next = reinterpret_cast<BlockHeader*>(
                    reinterpret_cast<char*>(current->next) + offset
                );
            }
            current = current->next;
        }
        
    } catch (...) {
        parent->deallocate(_trusted_memory, total_size);
        _trusted_memory = nullptr;
        throw;
    }
}

allocator_sorted_list &allocator_sorted_list::operator=(const allocator_sorted_list &other)
{
    if (this == &other) {
        return *this;
    }

    allocator_sorted_list temp(other);

    swap(temp);

    return *this;
}

bool allocator_sorted_list::do_is_equal(const std::pmr::memory_resource &other) const noexcept
{
    auto* other_cast = dynamic_cast<const allocator_sorted_list*>(&other);
    if (other_cast == nullptr) {
        return false;
    }

    if (this->get_parent_allocator() != other_cast->get_parent_allocator()) {
        return false;
    }

    if (this->get_pool_size() != other_cast->get_pool_size()) {
        return false;
    }

    if (this->get_fit_mode() != other_cast->get_fit_mode()) {
        return false;
    }

    return true;
}

void allocator_sorted_list::do_deallocate_sm(
    void *at)
{
    if (at == nullptr) {
        return;
    }

    std::lock_guard<std::mutex> lock(get_mutex());

    BlockHeader* block = reinterpret_cast<BlockHeader*>(
        static_cast<char*>(at) - sizeof(BlockHeader)
    );

    insert_into_free_list(block);

    coalesce(block);
}

inline void allocator_sorted_list::set_fit_mode(
    allocator_with_fit_mode::fit_mode mode)
{
    std::lock_guard<std::mutex> lock(get_mutex());

    fit_mode* mode_ptr = reinterpret_cast<fit_mode*>(
        static_cast<char*>(_trusted_memory) + sizeof(std::pmr::memory_resource*)
    );

    *mode_ptr = mode;
}

std::vector<allocator_test_utils::block_info> allocator_sorted_list::get_blocks_info() const noexcept
{
    std::vector<allocator_test_utils::block_info> result;

    if (_trusted_memory == nullptr) {
        return result;  // пустой вектор
    }

    void* pool_start = get_pool_start();
    if (pool_start == nullptr) {
        return result;
    }
    
    char* current = static_cast<char*>(pool_start);
    char* pool_end = current + get_pool_size();

    BlockHeader* free_list = get_free_list_head();

    while (current < pool_end) {
        BlockHeader* block = reinterpret_cast<BlockHeader*>(current);

        if (block->size == 0 || block->size > get_pool_size()) {
            break;
        }

        allocator_test_utils::block_info info;

        info.block_size = block->size - sizeof(BlockHeader);

        info.is_block_occupied = true;  // по умолчанию занят
        BlockHeader* free_current = free_list;
        while (free_current != nullptr) {
            if (free_current == block) {
                info.is_block_occupied = false;  // нашли в списке - свободен
                break;
            }
            free_current = free_current->next;
        }

        result.push_back(info);

        current += block->size;
    }
    
    return result;
}

// Возвращает vector<block_info> - список информации о блоках
// const - метод не изменяет объект
// Для внутреннего использования
std::vector<allocator_test_utils::block_info> allocator_sorted_list::get_blocks_info_inner() const
{
    if (_trusted_memory == nullptr) {
        throw std::runtime_error("Allocator not initialized");
    }

    void* pool_start = get_pool_start();
    if (pool_start == nullptr) {
        throw std::runtime_error("Pool not initialized");
    }

    size_t pool_size = get_pool_size();
    if (pool_size == 0) {
        throw std::runtime_error("Pool size is zero");
    }

    std::vector<allocator_test_utils::block_info> result;
    char* current = static_cast<char*>(pool_start);
    char* pool_end = current + pool_size;

    BlockHeader* free_list = get_free_list_head();

    while (current < pool_end) {
        BlockHeader* block = reinterpret_cast<BlockHeader*>(current);
        
        // Проверка целостности блока
        if (block->size == 0) {
            throw std::runtime_error("Zero size block detected");
        }
        
        if (block->size > pool_size) {
            throw std::runtime_error("Block size exceeds pool size");
        }
        
        if (current + block->size > pool_end) {
            throw std::runtime_error("Block extends beyond pool end");
        }
        
        // Создаем информацию о блоке
        allocator_test_utils::block_info info;
        info.block_size = block->size - sizeof(BlockHeader);
        
        // Определяем статус (свободен если в free_list)
        info.is_block_occupied = true;
        BlockHeader* free_current = free_list;
        while (free_current != nullptr) {
            if (free_current == block) {
                info.is_block_occupied = false;
                break;
            }
            free_current = free_current->next;
        }
        
        result.push_back(info);
        current += block->size;
    }

    if (current != pool_end) {
        throw std::runtime_error("Pool traversal mismatch");
    }
    
    return result;
}

allocator_sorted_list::sorted_free_iterator allocator_sorted_list::free_begin() const noexcept
{
    if (_trusted_memory == nullptr) {
        return sorted_free_iterator(nullptr);  // пустой итератор
    }

    BlockHeader* first_free = get_free_list_head();

    return sorted_free_iterator(first_free);
}

allocator_sorted_list::sorted_free_iterator allocator_sorted_list::free_end() const noexcept
{
    return sorted_free_iterator(nullptr);
}

allocator_sorted_list::sorted_iterator allocator_sorted_list::begin() const noexcept
{
     if (_trusted_memory == nullptr) {
        return end();  // если нет памяти, возвращаем end()
    }

    void* pool_start = get_pool_start();
    if (pool_start == nullptr) {
        return end();
    }

    return sorted_iterator(_trusted_memory);
}

allocator_sorted_list::sorted_iterator allocator_sorted_list::end() const noexcept
{
    if (_trusted_memory == nullptr) {
        return sorted_iterator(nullptr);
    }

    return sorted_iterator(nullptr);
}


bool allocator_sorted_list::sorted_free_iterator::operator==(
        const allocator_sorted_list::sorted_free_iterator & other) const noexcept
{
    return _free_ptr == other._free_ptr;
}

bool allocator_sorted_list::sorted_free_iterator::operator!=(
        const allocator_sorted_list::sorted_free_iterator &other) const noexcept
{
    return _free_ptr != other._free_ptr;
}

// ++it префиксный 
allocator_sorted_list::sorted_free_iterator &allocator_sorted_list::sorted_free_iterator::operator++() & noexcept
{
    if (_free_ptr != nullptr) {
        BlockHeader* current = reinterpret_cast<BlockHeader*>(_free_ptr);

        _free_ptr = current->next;
    }

    return *this;
}

// it++ постфиксный
allocator_sorted_list::sorted_free_iterator allocator_sorted_list::sorted_free_iterator::operator++(int n)
{
    sorted_free_iterator temp = *this;

    ++(*this);

    return temp;
}

size_t allocator_sorted_list::sorted_free_iterator::size() const noexcept
{
    if (_free_ptr == nullptr) {
        return 0;  // end-итератор не указывает на блок
    }

    const BlockHeader* block = reinterpret_cast<const BlockHeader*>(_free_ptr);

    if (block->size < sizeof(BlockHeader)) {
        return 0;
    }

    return block->size - sizeof(BlockHeader);
}

void *allocator_sorted_list::sorted_free_iterator::operator*() const noexcept
{
    if (_free_ptr == nullptr) {
        return nullptr;  // end-итератор возвращает nullptr
    }

    return static_cast<char*>(_free_ptr) + sizeof(BlockHeader);
}

allocator_sorted_list::sorted_free_iterator::sorted_free_iterator()
    : _free_ptr(nullptr) 
{
    
}

allocator_sorted_list::sorted_free_iterator::sorted_free_iterator(void *trusted)
    : _free_ptr(trusted)
{
    
}

bool allocator_sorted_list::sorted_iterator::operator==(const allocator_sorted_list::sorted_iterator & other) const noexcept
{
    return _current_ptr == other._current_ptr;
}

bool allocator_sorted_list::sorted_iterator::operator!=(const allocator_sorted_list::sorted_iterator &other) const noexcept
{
    return !(*this == other);
}

allocator_sorted_list::sorted_iterator &allocator_sorted_list::sorted_iterator::operator++() & noexcept
{
    if (_current_ptr != nullptr && _trusted_memory != nullptr) {
        BlockHeader* current = reinterpret_cast<BlockHeader*>(_current_ptr);
        _current_ptr = static_cast<char*>(_current_ptr) + current->size;

        char* meta = static_cast<char*>(_trusted_memory);
        size_t pool_size = *reinterpret_cast<size_t*>(
            meta + sizeof(std::pmr::memory_resource*) + sizeof(allocator_with_fit_mode::fit_mode)
        );
        void* pool_start = *reinterpret_cast<void**>(
            meta + sizeof(std::pmr::memory_resource*) + sizeof(allocator_with_fit_mode::fit_mode) + sizeof(size_t) + sizeof(std::mutex)
        );

        char* pool_end = static_cast<char*>(pool_start) + pool_size;

        if (static_cast<char*>(_current_ptr) >= pool_end) {
            _current_ptr = nullptr;
        }
    }
    return *this;
}

allocator_sorted_list::sorted_iterator allocator_sorted_list::sorted_iterator::operator++(int n)
{
    sorted_iterator old = *this;

    ++(*this);

    return old;
}

size_t allocator_sorted_list::sorted_iterator::size() const noexcept
{
    if (_current_ptr == nullptr) {
        return 0;  // end-итератор возвращает 0
    }

    const BlockHeader* block = reinterpret_cast<const BlockHeader*>(_current_ptr);

    if (block->size < sizeof(BlockHeader)) {
        return 0;
    }

    // Размер данных = общий размер блока - размер заголовка
    return block->size - sizeof(BlockHeader);
}

void *allocator_sorted_list::sorted_iterator::operator*() const noexcept
{
    if (_current_ptr == nullptr) {
        return nullptr;  // end-итератор возвращает nullptr
    }

    return static_cast<char*>(_current_ptr) + sizeof(BlockHeader);
}

allocator_sorted_list::sorted_iterator::sorted_iterator()
    : _free_ptr(nullptr)
    , _current_ptr(nullptr)
    , _trusted_memory(nullptr)
{
    
}

allocator_sorted_list::sorted_iterator::sorted_iterator(void *trusted)
    : _free_ptr(nullptr)
    , _trusted_memory(trusted)
{
    if (trusted == nullptr) {
        _current_ptr = nullptr;
        return;
    }

    char* meta_start = static_cast<char*>(trusted);
    
    // Смещение до pool_start = 
    // sizeof(parent) + sizeof(fit_mode) + sizeof(size_t) + sizeof(mutex)
    size_t offset = sizeof(std::pmr::memory_resource*) + 
                   sizeof(allocator_with_fit_mode::fit_mode) + 
                   sizeof(size_t) + 
                   sizeof(std::mutex);

    void** pool_start_ptr = reinterpret_cast<void**>(meta_start + offset);
    _current_ptr = *pool_start_ptr;

    if (_current_ptr == nullptr) {
        _current_ptr = nullptr;
    }
}

bool allocator_sorted_list::sorted_iterator::occupied() const noexcept
{
    if (_current_ptr == nullptr || _trusted_memory == nullptr) {
        return false;  // end-итератор не указывает на блок
    }

    char* meta = static_cast<char*>(_trusted_memory);

    size_t offset = sizeof(std::pmr::memory_resource*) + 
                   sizeof(allocator_with_fit_mode::fit_mode) + 
                   sizeof(size_t) + 
                   sizeof(std::mutex) + 
                   sizeof(void*);  // pool_start
    
    BlockHeader** free_list_head_ptr = reinterpret_cast<BlockHeader**>(meta + offset);
    BlockHeader* free_list = *free_list_head_ptr;

    BlockHeader* current_free = free_list;
    while (current_free != nullptr) {
        if (current_free == reinterpret_cast<BlockHeader*>(_current_ptr)) {
            return false;  // блок найден в списке свободных - значит свободен
        }
        current_free = current_free->next;
    }

    return true;
}
