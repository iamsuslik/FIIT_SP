#include <not_implemented.h>
#include "../include/allocator_global_heap.h"
#include <mutex> 

std::mutex allocator_global_heap::allocation_mutex;

allocator_global_heap::allocator_global_heap()
{

}

[[nodiscard]] void *allocator_global_heap::do_allocate_sm(
    size_t size)
{
    std::lock_guard<std::mutex> lock(allocation_mutex);

    void* ptr = ::operator new(size, std::nothrow);

    if (ptr == nullptr) {
        throw std::bad_alloc();
    }

    return ptr;

}

void allocator_global_heap::do_deallocate_sm(
    void *at)
{
    if (at == nullptr) {
        return;
    }

    allocation_mutex.lock();

    try {
        ::operator delete(at);
        allocation_mutex.unlock();
    } catch (...) {
        allocation_mutex.unlock();
        throw;
    }

    // или std::lock_guard<std::mutex> lock(allocation_mutex);
    // ::operator delete(at);
}

allocator_global_heap::~allocator_global_heap()
{
    // у объектов нет своих ресурсов -> нечего освобождать
}

allocator_global_heap::allocator_global_heap(const allocator_global_heap &other)
{

}

allocator_global_heap &allocator_global_heap::operator=(const allocator_global_heap &other)
{
    if (this != &other) {
        allocator_dbg_helper::operator=(other);
        smart_mem_resource::operator=(other);
    }
    return *this;
}

bool allocator_global_heap::do_is_equal(const std::pmr::memory_resource &other) const noexcept
{
    return dynamic_cast<const allocator_global_heap*>(&other) != nullptr;
}

allocator_global_heap::allocator_global_heap(allocator_global_heap &&other) noexcept
    : allocator_dbg_helper(std::move(other))
{

}

allocator_global_heap &allocator_global_heap::operator=(allocator_global_heap &&other) noexcept
{
    if (this != &other) {
        allocator_dbg_helper::operator=(std::move(other));
    }
    return *this;
}



// .\allocator\allocator_global_heap\tests\Debug\sys_prog_allctr_allctr_glbl_hp_tests.exe
