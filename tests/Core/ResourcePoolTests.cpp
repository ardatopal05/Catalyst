#include <doctest/doctest.h>
#include "Core/ResourcePool.h"

#include <memory>

using namespace Catalyst;

namespace {
	struct Resource {
		int value = 0;
		explicit Resource(int v) : value(v) {}
	};

	// Yıkıcısının çağrıldığını sayan kaynak: remove() sahipliği gerçekten bırakıyor mu?
	struct Tracked {
		int* destroyed;
		explicit Tracked(int* counter) : destroyed(counter) {}
		~Tracked() { ++*destroyed; }
	};
}

TEST_SUITE("ResourcePool") {
	TEST_CASE("add geçerli bir handle döner, resolve kaynağı verir") {
		ResourcePool<Resource> pool;
		auto handle = pool.add(std::make_unique<Resource>(42));

		REQUIRE(pool.isValid(handle));
		Resource* resource = pool.resolve(handle);
		REQUIRE(resource != nullptr);
		CHECK(resource->value == 42);
	}

	TEST_CASE("farklı kaynaklar farklı slot'lara yerleşir") {
		ResourcePool<Resource> pool;
		auto a = pool.add(std::make_unique<Resource>(1));
		auto b = pool.add(std::make_unique<Resource>(2));

		CHECK(a.index != b.index);
		CHECK(pool.resolve(a)->value == 1);
		CHECK(pool.resolve(b)->value == 2);
	}

	TEST_CASE("remove handle'ı geçersiz kılar ve kaynağı yok eder") {
		int destroyed = 0;
		ResourcePool<Tracked> pool;
		auto handle = pool.add(std::make_unique<Tracked>(&destroyed));

		pool.remove(handle);

		CHECK(destroyed == 1);
		CHECK_FALSE(pool.isValid(handle));
		CHECK(pool.resolve(handle) == nullptr);
	}

	TEST_CASE("boşalan slot yeniden kullanılır, generation artar") {
		ResourcePool<Resource> pool;
		auto first = pool.add(std::make_unique<Resource>(1));
		pool.remove(first);
		auto second = pool.add(std::make_unique<Resource>(2));

		CHECK(second.index == first.index);
		CHECK(second.generation == first.generation + 1);
	}

	TEST_CASE("eski (stale) handle, slot yeniden kullanılınca yeni kaynağa erişemez") {
		ResourcePool<Resource> pool;
		auto stale = pool.add(std::make_unique<Resource>(1));
		pool.remove(stale);
		auto fresh = pool.add(std::make_unique<Resource>(2));

		CHECK_FALSE(pool.isValid(stale));
		CHECK(pool.resolve(stale) == nullptr);
		REQUIRE(pool.resolve(fresh) != nullptr);
		CHECK(pool.resolve(fresh)->value == 2);
	}

	TEST_CASE("aynı handle'ı iki kez remove etmek zararsızdır") {
		int destroyed = 0;
		ResourcePool<Tracked> pool;
		auto handle = pool.add(std::make_unique<Tracked>(&destroyed));

		pool.remove(handle);
		pool.remove(handle);

		CHECK(destroyed == 1);
		// İkinci remove slot'u ikinci kez boş listesine eklememeli: iki yeni kaynak iki farklı slot almalı.
		auto a = pool.add(std::make_unique<Tracked>(&destroyed));
		auto b = pool.add(std::make_unique<Tracked>(&destroyed));
		CHECK(a.index != b.index);
	}

	TEST_CASE("geçersiz ve aralık dışı handle'lar reddedilir") {
		ResourcePool<Resource> pool;
		pool.add(std::make_unique<Resource>(1));

		CHECK_FALSE(pool.isValid(Handle<Resource>{}));
		CHECK_FALSE(pool.isValid(Handle<Resource>{ 99, 0 }));
		CHECK(pool.resolve(Handle<Resource>{ 99, 0 }) == nullptr);
		pool.remove(Handle<Resource>{ 99, 0 });	// çökmemeli
	}

	TEST_CASE("pool yok edilince kaynaklar da yok edilir") {
		int destroyed = 0;
		{
			ResourcePool<Tracked> pool;
			pool.add(std::make_unique<Tracked>(&destroyed));
			pool.add(std::make_unique<Tracked>(&destroyed));
		}
		CHECK(destroyed == 2);
	}

	TEST_CASE("take sahipliği döner ve handle'ı geçersiz kılar") {
		int destroyed = 0;
		ResourcePool<Tracked> pool;
		auto handle = pool.add(std::make_unique<Tracked>(&destroyed));

		std::unique_ptr<Tracked> owned = pool.take(handle);
		REQUIRE(owned != nullptr);
		CHECK(destroyed == 0);	// sahiplik bizde, henüz yok edilmedi
		CHECK_FALSE(pool.isValid(handle));
		CHECK(pool.take(handle) == nullptr);

		owned.reset();
		CHECK(destroyed == 1);
	}

	TEST_CASE("forEach yalnızca yaşayan kaynakları geçerli handle'larıyla gezer") {
		ResourcePool<Resource> pool;
		auto a = pool.add(std::make_unique<Resource>(1));
		auto b = pool.add(std::make_unique<Resource>(2));
		auto c = pool.add(std::make_unique<Resource>(3));
		pool.remove(b);

		int sum = 0, count = 0;
		pool.forEach([&](ResourcePool<Resource>::HandleType handle, Resource& resource) {
			CHECK(pool.isValid(handle));
			CHECK(pool.resolve(handle) == &resource);
			sum += resource.value;
			++count;
		});
		CHECK(count == 2);
		CHECK(sum == 4);
		CHECK(pool.size() == 2);
		(void)a; (void)c;
	}
}
