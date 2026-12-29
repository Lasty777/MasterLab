#pragma once
#include <initializer_list>
#include <memory>
#include <vector>

namespace ml {
// A timeline can be read simultaneously by the UI, the audio worker, offline
// exports and undo history. Reads and ordinary iteration are always const.
// edit() detaches exactly once. Never retain a mutable reference across a
// project copy (including history.push), or across any subsequent publish.
template<class T> class Series {
    using Storage=std::vector<T>;
    std::shared_ptr<Storage> data_;
public:
    using value_type=T;
    using const_iterator=typename Storage::const_iterator;
    Series()=default;
    Series(Storage v):data_(std::make_shared<Storage>(std::move(v))){}
    Series(std::initializer_list<T> init):Series(Storage(init)){}
    const Storage& read()const{
        static const Storage empty;
        return data_?*data_:empty;
    }
    Storage& edit(){
        if(!data_)data_=std::make_shared<Storage>();
        else if(data_.use_count()!=1)data_=std::make_shared<Storage>(*data_);
        return *data_;
    }
    bool shares(const Series& other)const{return data_==other.data_;}
    bool operator==(const Series& other)const{return shares(other)||read()==other.read();}
    operator const Storage&()const{return read();}
    const_iterator begin()const{return read().begin();}
    const_iterator end()const{return read().end();}
    auto rbegin()const{return read().rbegin();}
    auto rend()const{return read().rend();}
    const T& operator[](size_t i)const{return read()[i];}
    const T& at(size_t i)const{return read().at(i);}
    const T& front()const{return read().front();}
    const T& back()const{return read().back();}
    const T* data()const{return read().data();}
    size_t size()const{return data_?data_->size():0;}
    bool empty()const{return size()==0;}
    void clear(){data_.reset();}
    void reserve(size_t n){if(n>read().capacity())edit().reserve(n);}
    void push_back(T item){edit().push_back(std::move(item));}
    void erase(const_iterator it){
        auto index=it-begin();
        auto& dst=edit();
        dst.erase(dst.begin()+index);
    }
};
}
