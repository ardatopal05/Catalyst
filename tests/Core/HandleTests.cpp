#include <doctest/doctest.h>
#include "Core/Handle.h"

using namespace Catalyst;

namespace {
	struct Foo {};
}

TEST_SUITE("Handle") {
	TEST_CASE("varsayılan handle geçersizdir") {
		Handle<Foo> handle;
		CHECK_FALSE(handle.isValid());
		CHECK(handle.index == Handle<Foo>::InvalidIndex);
		CHECK(handle.generation == 0);
	}

	TEST_CASE("index'i olan handle geçerli sayılır") {
		Handle<Foo> handle{ 0, 0 };
		CHECK(handle.isValid());
	}

	TEST_CASE("eşitlik index ve generation'ın ikisine de bakar") {
		Handle<Foo> a{ 3, 1 };
		Handle<Foo> sameAsA{ 3, 1 };
		Handle<Foo> otherGeneration{ 3, 2 };
		Handle<Foo> otherIndex{ 4, 1 };

		CHECK(a == sameAsA);
		CHECK(a != otherGeneration);
		CHECK(a != otherIndex);
	}
}
